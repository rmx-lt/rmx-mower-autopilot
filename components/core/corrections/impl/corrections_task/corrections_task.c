#include <string.h>
#include "caster_message.h"
#include "caster_session.h"
#include "caster_state.h"
#include "corrections.h"
#include "corrections_start.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss_correction.h"
#include "gnss_gga.h"
#include "internet.h"
#include "logbook_secret.h"
#include "storage_caster.h"

#define TAG "corrections"
#define TICK_MS 500
#define ANSWER_US 15000000
#define QUIET_US 30000000
#define PLACE_US 10000000 /* the server stops without the position */

static const char NO_ANSWER[] = "the NTRIP server does not answer", LOST[] = "the connection to the NTRIP server was lost";

static TaskHandle_t s_task;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next two */
static corrections_status_t s_status;
static int64_t s_changed_us;

static caster_state_t s_state;
static uint8_t s_data[2 * CASTER_MESSAGE_CORRECTION];

static void report(bool known, bool up, const char *error)
{
    if (known == s_status.known && up == s_status.up && error == s_status.error) return;
    if (up) ESP_LOGI(TAG, "they arrive");
    else if (known && error) ESP_LOGW(TAG, "%s", error);
    portENTER_CRITICAL(&s_lock);
    if (up != s_status.up || known != s_status.known) s_changed_us = esp_timer_get_time();
    s_status.known = known;
    s_status.up = up;
    s_status.error = error;
    portEXIT_CRITICAL(&s_lock);
}

static void count(uint32_t sent, uint32_t received)
{
    portENTER_CRITICAL(&s_lock);
    s_status.sent += sent;
    s_status.received += received;
    portEXIT_CRITICAL(&s_lock);
}

static void wipe(void *data, size_t size)
{
    for (size_t i = 0; i < size; i++) ((volatile char *)data)[i] = 0;
}

/* Returns if a login is stored. The logs for the server know its secrets before anything uses it. */
static bool read_login(void)
{
    storage_caster_t caster;
    if (!storage_caster_get(&caster)) return false;
    char text[CASTER_MESSAGE_LOGIN_SIZE];
    caster_message_write_login(text, sizeof text, caster.user, caster.password);
    logbook_secret_set(LOGBOOK_NTRIP_LOGIN, text);
    logbook_secret_set(LOGBOOK_NTRIP_PASSWORD, caster.password);
    logbook_secret_set(LOGBOOK_NTRIP_USER, caster.user);
    wipe(&caster, sizeof caster);
    wipe(text, sizeof text);
    return true;
}

static bool is_online(void)
{
    internet_status_t internet;
    internet_read(&internet);
    return internet.online;
}

static bool send_text(const char *text, size_t size)
{
    if (!caster_session_send(text, size)) return false;
    count(size, 0);
    return true;
}

static bool ask(void)
{
    storage_caster_t login;
    char gga[GNSS_GGA_SIZE], request[640];
    size_t size = 0;
    if (gnss_gga_read(gga) && storage_caster_get(&login) && caster_session_open(login.host, login.port)) {
        size = caster_message_write_request(request, sizeof request, login.host, login.port, login.mountpoint, login.user, login.password, gga);
    }
    const bool sent = size && send_text(request, size);
    wipe(&login, sizeof login);
    wipe(request, sizeof request);
    return sent;
}

/* Gives the whole corrections to the module and returns how many bytes stay. */
static size_t give(size_t size, int64_t *heard_us)
{
    size_t at = 0, skip, correction;
    while ((correction = caster_message_find_correction(s_data + at, size - at, &skip)) != 0) {
        gnss_correction_write(s_data + at + skip, correction);
        at += skip + correction;
        *heard_us = esp_timer_get_time();
        caster_state_hear(&s_state, *heard_us);
        report(true, true, NULL);
    }
    at += skip;
    memmove(s_data, s_data + at, size - at);
    return size - at;
}

/* One connection. Returns why it ended, NULL: another login is stored. */
static const char *carry(unsigned login, bool *refused)
{
    if (!ask()) return NO_ANSWER;
    int64_t heard_us = esp_timer_get_time(), place_us = heard_us;
    size_t size = 0;
    bool streams = false;
    while (storage_caster_count() == login) {
        if (!is_online()) return LOST;
        const int64_t now = esp_timer_get_time();
        if (!streams && now - heard_us >= ANSWER_US) return NO_ANSWER;
        if (now - heard_us >= QUIET_US) return "the NTRIP server sends no corrections";
        char gga[GNSS_GGA_SIZE];
        if (streams && now - place_us >= PLACE_US && gnss_gga_read(gga)) {
            if (!send_text(gga, strlen(gga))) return LOST;
            place_us = now;
        }
        const int got = caster_session_receive(s_data + size, sizeof s_data - size);
        if (got < 0) return streams ? LOST : NO_ANSWER;
        count(0, got);
        size += got;
        if (!streams) {
            size_t end;
            const caster_message_answer_t answer = caster_message_read_answer((const char *)s_data, size, &end);
            if (answer == CASTER_MESSAGE_PART) continue;
            *refused = answer == CASTER_MESSAGE_LOGIN || answer == CASTER_MESSAGE_MOUNTPOINT;
            if (answer == CASTER_MESSAGE_LOGIN) return "the NTRIP server refused the login";
            if (answer == CASTER_MESSAGE_MOUNTPOINT) return "the NTRIP server does not know the mount point";
            if (answer == CASTER_MESSAGE_OTHER) return "the NTRIP server gave an unknown answer";
            streams = true;
            heard_us = now;
            memmove(s_data, s_data + end, size -= end);
        }
        size = give(size, &heard_us);
    }
    return NULL;
}

static void run(void *arg)
{
    const char *trouble = NULL;
    unsigned login = storage_caster_count() - 1;
    bool known = false;
    for (;; vTaskDelay(pdMS_TO_TICKS(TICK_MS))) {
        const unsigned stored = storage_caster_count();
        if (stored != login) {
            known = read_login();
            login = stored;
            s_state = (caster_state_t){0};
            trouble = "the first connection runs";
        }
        char gga[GNSS_GGA_SIZE];
        const char *const missing = !known ? "no login" : !is_online() ? "no internet" : !gnss_gga_read(gga) ? "the GNSS module has no position yet" : NULL;
        report(known, false, missing ? missing : trouble);
        if (missing || !caster_state_is_due(&s_state, esp_timer_get_time())) continue;
        bool refused = false;
        trouble = carry(login, &refused);
        caster_session_close();
        if (trouble) caster_state_end(&s_state, refused, esp_timer_get_time());
    }
}

esp_err_t corrections_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = storage_caster_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = gnss_gga_init();
    if (err == ESP_OK) err = gnss_correction_init();
    if (err == ESP_OK) err = logbook_secret_init();
    if (err != ESP_OK) return err;
    read_login();
    return xTaskCreate(run, "corrections", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t corrections_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

void corrections_read(corrections_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_status;
    const int64_t changed_us = s_changed_us;
    portEXIT_CRITICAL(&s_lock);
    out->seconds = (esp_timer_get_time() - changed_us) / 1000000;
}
