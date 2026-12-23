#include <stdlib.h>
#include <string.h>
#include "certificate_name.h"
#include "certificate_new.h"
#include "code_message.h"
#include "code_page.h"
#include "code_state.h"
#include "control_borrow.h"
#include "enrollment_login.h"
#include "enrollment_page.h"
#include "enrollment_start.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "internet.h"
#include "internet_clock.h"
#include "server_request.h"

#define TICK_MS 200
#define BORROW_MS 1000
#define MOTORS_OFF_MS 100
#define REFUSALS 3
#define MAX_ANSWER 16384

static const char *TAG = "code";
static TaskHandle_t s_task;
static SemaphoreHandle_t s_mutex; /* the next three */
static code_state_t s_state;
static code_message_code_t s_code; /* only in memory: after a restart the mower needs a new one */
static int s_refusals;

static void lock(void) { xSemaphoreTake(s_mutex, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mutex); }

static bool is_online(void)
{
    internet_status_t internet;
    internet_read(&internet);
    return internet.online;
}

/* Unix time, 0 while the clock is not set */
static uint32_t clock_now(void)
{
    double now;
    return internet_clock_read(&now) ? (uint32_t)now : 0;
}

static bool is_needed(void) { return s_refusals >= REFUSALS || certificate_new_needed(clock_now()); }

static void take_code(const char *answer)
{
    code_message_code_t code;
    const bool good = code_message_read_code(answer, server_request_address(), &code);
    lock();
    if (good) {
        s_code = code;
        code_state_take_code(&s_state, code.expires_in_s, code.interval_s, esp_timer_get_time());
    } else {
        code_state_take_answer(&s_state, CODE_STATE_ASK, 0, 0, esp_timer_get_time());
    }
    unlock();
    if (good) ESP_LOGI(TAG, "the page of the mower shows a code");
}

/* Returns what is wrong, or NULL. A write to the flash waits until nobody drives. */
static const char *store(const code_message_certificates_t *c)
{
    while (!control_borrow_take()) vTaskDelay(pdMS_TO_TICKS(BORROW_MS));
    vTaskDelay(pdMS_TO_TICKS(MOTORS_OFF_MS));
    const char *wrong = certificate_new_save(c->name, c->login, c->link, clock_now());
    control_borrow_release();
    return wrong;
}

static void take_certificates(const char *answer)
{
    code_message_certificates_t certificates;
    const bool good = code_message_read_certificates(answer, &certificates);
    const char *wrong = good ? store(&certificates) : NULL;
    code_message_free(&certificates);
    lock();
    if (!good) {
        code_state_take_answer(&s_state, CODE_STATE_COLLECT, 0, 0, esp_timer_get_time());
    } else {
        s_code = (code_message_code_t){0};
        if (wrong) code_state_fail(&s_state, wrong);
        else s_refusals = 0;
    }
    unlock();
    if (wrong) ESP_LOGE(TAG, "the new certificates are not used: %s", wrong);
    else if (good) ESP_LOGI(TAG, "the new certificates are stored");
}

static void ask_server(code_state_action_t action)
{
    const bool ask = action == CODE_STATE_ASK;
    char *request = ask ? certificate_new_request() : NULL;
    char *json = !ask ? code_message_write_collect(s_code.device_code) : request ? code_message_write_ask(request) : NULL;
    char *answer = malloc(MAX_ANSWER + 1);
    int status = 0, retry_after_s = 0;
    if (json && answer) status = server_request_post(ask ? "/api/mower-codes" : "/api/mower-codes/collect", json, answer, MAX_ANSWER + 1, &retry_after_s);
    free(request);
    free(json);
    if (status == 200 && ask) {
        take_code(answer);
    } else if (status == 200) {
        take_certificates(answer);
    } else {
        lock();
        code_state_take_answer(&s_state, action, status, retry_after_s, esp_timer_get_time());
        unlock();
        if (status != 202) ESP_LOGW(TAG, "the server answers with status %d", status);
    }
    if (answer) memset(answer, 0, MAX_ANSWER + 1); /* it can hold a private key */
    free(answer);
}

static void run(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        const bool ready = is_online() && clock_now();
        lock();
        const code_state_action_t action = code_state_next(&s_state, is_needed(), ready, esp_timer_get_time());
        unlock();
        if (action != CODE_STATE_REST) ask_server(action);
    }
}

esp_err_t enrollment_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = certificate_new_init();
    if (err == ESP_OK) err = certificate_name_init();
    if (err == ESP_OK) err = control_borrow_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = internet_clock_init();
    if (err != ESP_OK) return err;
    if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex) return ESP_ERR_NO_MEM;
    code_state_begin(&s_state);
    return xTaskCreate(run, "code", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t enrollment_page_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

static const char *what_it_waits_for(bool online)
{
    if (!online) return "The mower has no internet";
    if (!clock_now()) return "The mower does not know the time yet";
    return s_state.trouble ? "The server does not answer. The mower tries again" : "The mower asks the server for a code";
}

char *enrollment_page_open(void)
{
    char name[CERTIFICATE_NAME_SIZE];
    certificate_name_read(name);
    name[strcspn(name, ".")] = 0;
    const bool online = is_online();
    const int64_t now = esp_timer_get_time();
    lock();
    code_state_open(&s_state, now);
    code_page_t page = {.refused = s_refusals >= REFUSALS, .online = online, .name = name};
    if (!is_needed()) {
        page.kind = CODE_PAGE_DONE;
    } else if (s_state.phase == CODE_STATE_FAILED) {
        page.kind = CODE_PAGE_FAILED;
        page.reason = s_state.why;
    } else if (s_state.phase == CODE_STATE_WAITING) {
        page.kind = CODE_PAGE_WAITING;
        page.code = s_code.user_code;
        page.link = s_code.link;
        page.minutes = code_state_minutes(&s_state, now);
    } else {
        page.reason = what_it_waits_for(online);
    }
    char *text = code_page_write(&page);
    unlock();
    return text;
}

esp_err_t enrollment_login_init(void) { return enrollment_page_init(); }

void enrollment_login_refused(void)
{
    lock();
    if (s_refusals < REFUSALS) s_refusals++;
    unlock();
}

void enrollment_login_worked(void)
{
    lock();
    s_refusals = 0;
    unlock();
}
