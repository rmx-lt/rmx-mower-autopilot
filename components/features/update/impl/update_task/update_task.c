#include <stdio.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "firmware_file.h"
#include "firmware_signature.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "storage_boot.h"
#include "storage_firmware.h"
#include "storage_update.h"
#include "update.h"
#include "update_link.h"
#include "update_start.h"

#define SECOND 1000000LL
#define REQUESTS 6 /* for one part: the first and 5 repeats */
#define ANSWER_US (10 * SECOND)
#define LOST_LINK_US (300 * SECOND)
#define TRIAL_US (300 * SECOND) /* the server waits 10 minutes, and the old version needs one to say that it runs again */
#define LINK_POLL_MS 10
#define IDLE_POLL_MS 100

typedef enum { IDLE, ORDERED, WORKS, RESTARTS, ON_TRIAL, ENDED } phase_t;
typedef enum { NOTHING, PART, REFUSED } answer_t;
typedef struct { const char *error, *text; } result_t; /* no error: good */

static const char *TAG = "update";
static const result_t GOOD, CANCELLED = {"cancelled", "Stopped by a command"};

static TaskHandle_t s_task;
static const char *s_key;
static SemaphoreHandle_t s_mutex; /* everything below */
static phase_t s_phase;
static bool s_cancelled, s_standing;
static update_order_t s_order;
static storage_update_t s_open;
static result_t s_result;
static update_link_send_t s_send;
static char s_request[24]; /* the id that waits for its answer, or empty */
static answer_t s_answer;
static uint8_t *s_message; /* of FIRMWARE_FILE_MESSAGE bytes, and kept. Not fixed data: see main/start_memory.ld */
static firmware_file_part_t s_part;

static void lock(void) { xSemaphoreTake(s_mutex, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mutex); }

static bool is_cancelled(void)
{
    lock();
    const bool cancelled = s_cancelled;
    unlock();
    return cancelled;
}

/* Waits for a lost connection. */
static result_t ask(uint32_t number)
{
    static unsigned requests;
    char json[240];
    const int64_t end = esp_timer_get_time() + LOST_LINK_US;
    do {
        lock();
        const update_link_send_t send = s_send;
        s_answer = NOTHING;
        snprintf(s_request, sizeof s_request, "u%u-%u", (unsigned)storage_boot_count(), ++requests);
        firmware_file_write_request(json, sizeof json, s_request, s_order.file, number);
        unlock();
        if (send && send(json)) return GOOD;
        vTaskDelay(pdMS_TO_TICKS(IDLE_POLL_MS));
        if (is_cancelled()) return CANCELLED;
    } while (esp_timer_get_time() < end);
    return (result_t){"download_failed", "The connection to the server is lost"};
}

/* The part is then in s_part, until the next request. */
static result_t fetch(uint32_t number)
{
    for (int i = 0; i < REQUESTS; i++) {
        const result_t asked = ask(number);
        if (asked.error) return asked;
        for (const int64_t end = esp_timer_get_time() + ANSWER_US; esp_timer_get_time() < end;) {
            lock();
            const answer_t answer = s_answer;
            const bool cancelled = s_cancelled;
            unlock();
            if (cancelled) return CANCELLED;
            if (answer == PART) return GOOD;
            if (answer == REFUSED) return (result_t){"download_failed", "The server refused the file"};
            vTaskDelay(pdMS_TO_TICKS(LINK_POLL_MS));
        }
        ESP_LOGW(TAG, "no answer for part %u", (unsigned)number);
    }
    return (result_t){"download_failed", "The server does not answer"};
}

static result_t check_first(void)
{
    if (s_part.size > storage_firmware_size()) return (result_t){"bad_size", "The file is too large"};
    if (s_order.size && s_part.size != s_order.size) return (result_t){"bad_size", "The file has another size than the command"};
    if (!firmware_file_is_version(&s_part, esp_app_get_description()->project_name, s_order.version)) {
        return (result_t){"bad_image", "The file is not the wanted version of this firmware"};
    }
    return GOOD;
}

static result_t download(firmware_file_t *file)
{
    do {
        result_t result = fetch(file->next);
        if (!result.error && file->next == 0) result = check_first();
        if (result.error) return result;
        if (!firmware_file_add(file, &s_part)) return (result_t){"bad_image", "The parts do not fit together"};
        if (storage_firmware_write(s_part.data, s_part.length) != ESP_OK) return (result_t){"failed", "The flash cannot be written"};
        if (file->next % (file->count / 10 + 1) == 0) ESP_LOGI(TAG, "%u of %u parts", (unsigned)file->next, (unsigned)file->count);
    } while (!firmware_file_is_whole(file));
    return GOOD;
}

/* False if a cancel came first. After it, a cancel has no effect. */
static bool leave(void)
{
    lock();
    const bool go = !s_cancelled;
    if (go) s_phase = RESTARTS;
    unlock();
    return go;
}

/* Returns only after a failure. */
static result_t install(void)
{
    static firmware_file_t file;
    file = (firmware_file_t){0};
    if (!s_message) return (result_t){"failed", "The mower has no memory for updates"};
    if (!s_key[0]) return (result_t){"failed", "This firmware has no key for updates"};
    if (storage_firmware_begin() != ESP_OK) return (result_t){"failed", "The flash cannot be written"};
    result_t result = download(&file);
    if (!firmware_file_finish(&file) && !result.error) result = (result_t){"bad_image", "The file is damaged"};
    if (!result.error && !firmware_signature_is_good(s_part.data, s_part.length, file.signed_hash, s_key)) {
        result = (result_t){"bad_image", "The signature is wrong"};
    }
    if (result.error) {
        storage_firmware_drop();
        return result;
    }
    const esp_err_t err = storage_firmware_finish();
    if (err == ESP_ERR_INVALID_ARG) return (result_t){"bad_image", "The file is damaged"};
    if (err != ESP_OK) return (result_t){"failed", "The flash cannot be written"};
    if (!leave()) return CANCELLED;
    s_open.restarted = true;
    if (storage_update_set(&s_open) != ESP_OK || storage_firmware_select() != ESP_OK) return (result_t){"failed", "The flash cannot be written"};
    ESP_LOGI(TAG, "restart into %s", s_open.version);
    esp_restart();
    return GOOD;
}

static void end(result_t result)
{
    if (result.error) ESP_LOGE(TAG, "%s: %s", result.error, result.text);
    lock();
    s_result = result;
    s_request[0] = 0;
    s_phase = ENDED;
    unlock();
}

static void update(void)
{
    bool standing;
    do {
        vTaskDelay(pdMS_TO_TICKS(IDLE_POLL_MS));
        if (is_cancelled()) {
            end(CANCELLED);
            return;
        }
        lock();
        standing = s_standing;
        unlock();
    } while (!standing);
    lock();
    s_phase = WORKS;
    unlock();
    ESP_LOGI(TAG, "from %s to %s", s_open.before, s_open.version);
    end(storage_update_set(&s_open) == ESP_OK ? install() : (result_t){"failed", "The flash cannot be written"});
}

/* This version stays only if it reaches the server. */
static void try_out(void)
{
    ESP_LOGW(TAG, "%s is on trial", esp_app_get_description()->version);
    for (;;) {
        lock();
        const bool reached = s_send;
        unlock();
        if (reached && storage_firmware_confirm() == ESP_OK) break;
        if (esp_timer_get_time() >= TRIAL_US) {
            ESP_LOGE(TAG, "the server is not reached. The version before starts again");
            esp_restart();
        }
        vTaskDelay(pdMS_TO_TICKS(IDLE_POLL_MS));
    }
    ESP_LOGI(TAG, "%s stays", esp_app_get_description()->version);
}

/* The end of an update that was open at the start. */
static void settle(void)
{
    if (strcmp(s_open.version, esp_app_get_description()->version) == 0) {
        lock();
        memcpy(s_open.previous, s_open.before, sizeof s_open.previous);
        unlock();
        storage_update_set(&s_open);
        end(GOOD);
    } else if (s_open.restarted) {
        end((result_t){"rolled_back", "The new version did not reach the server"});
    } else {
        end((result_t){"download_failed", "The mower restarted during the download"});
    }
}

static void run(void *arg)
{
    if (s_phase == ON_TRIAL) try_out();
    if (s_open.id[0]) settle();
    else s_phase = IDLE;
    for (;;) {
        lock();
        const bool ordered = s_phase == ORDERED;
        unlock();
        if (ordered) update();
        vTaskDelay(pdMS_TO_TICKS(IDLE_POLL_MS));
    }
}

esp_err_t update_start_init(const char *key_sha256, unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    s_key = key_sha256;
    esp_err_t err = storage_boot_init();
    if (err == ESP_OK) err = storage_update_init();
    if (err == ESP_OK) err = storage_firmware_init();
    if (err != ESP_OK) return err;
    if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) return ESP_ERR_NO_MEM;
    s_message = heap_caps_malloc(FIRMWARE_FILE_MESSAGE, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_message) ESP_LOGE(TAG, "no memory for updates"); /* the mower still drives */
    storage_update_get(&s_open);
    if (storage_firmware_is_on_trial()) s_phase = ON_TRIAL;
    return xTaskCreate(run, "update", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t update_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

void update_begin(const update_order_t *order)
{
    lock();
    s_order = *order;
    memcpy(s_open.id, order->id, sizeof s_open.id);
    memcpy(s_open.version, order->version, sizeof s_open.version);
    snprintf(s_open.before, sizeof s_open.before, "%s", esp_app_get_description()->version);
    s_open.restarted = false;
    s_cancelled = s_standing = false;
    s_phase = ORDERED;
    unlock();
}

void update_cancel(void)
{
    lock();
    if (s_phase == ORDERED || s_phase == WORKS) s_cancelled = true;
    unlock();
}

void update_motors_set(bool standing)
{
    lock();
    s_standing = standing;
    unlock();
}

void update_read(update_status_t *out)
{
    lock();
    *out = (update_status_t){.ended = s_phase == ENDED, .error = s_result.error, .text = s_result.text};
    out->busy = s_phase != IDLE && s_phase != ENDED;
    memcpy(out->id, s_open.id, sizeof out->id);
    memcpy(out->previous, s_open.previous, sizeof out->previous);
    unlock();
}

void update_close(void)
{
    lock();
    s_open.id[0] = 0;
    s_phase = IDLE;
    unlock();
    storage_update_set(&s_open);
}

esp_err_t update_link_init(void) { return update_init(); }

void update_link_open(update_link_send_t send)
{
    lock();
    s_send = send;
    unlock();
}

void update_link_close(void) { update_link_open(NULL); }

void update_link_receive_chunk(const void *message, size_t size)
{
    lock();
    if (s_request[0] && s_answer == NOTHING && size <= FIRMWARE_FILE_MESSAGE) {
        memcpy(s_message, message, size);
        if (firmware_file_read_part(s_message, size, s_request, &s_part)) s_answer = PART;
    }
    unlock();
}

void update_link_receive_error(const char *json)
{
    lock();
    if (s_request[0] && s_answer == NOTHING && firmware_file_read_error(json, s_request)) s_answer = REFUSED;
    unlock();
}
