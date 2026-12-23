#include <stdatomic.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "internet.h"
#include "internet_pause.h"
#include "internet_start.h"
#include "modem_session.h"

/* The server of the mower. Any public host that is always there is good for this. */
#define HOST "app.rmx.lt"
#define PORT 443

/* Times of the SIM7600: https://github.com/jRmx0/esp-knowledge/blob/main/chips/sim7600.md */
#define OFF_PRESS_MS 3000
#define ON_PRESS_MS 500
#define OFF_S 40 /* it takes about 20 s */
#define OFF_TRIES 3 /* a modem that still starts does not switch off */
#define ON_S 10
#define ANSWER_S 60 /* it takes about 19 s */
#define NETWORK_S 120
#define CONNECT_MS 60000
#define REACH_MS 20000
#define REACH_TRIES 3
#define AGAIN_S 10
#define POLL_MS 100

static const char *TAG = "internet";
static TaskHandle_t s_task;
static atomic_bool s_online;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_pause_wanted, s_paused;

static bool pause_wanted(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool wanted = s_pause_wanted;
    portEXIT_CRITICAL(&s_lock);
    return wanted;
}

static bool leave_pause(void)
{
    portENTER_CRITICAL(&s_lock);
    s_paused = s_pause_wanted;
    portEXIT_CRITICAL(&s_lock);
    return !s_paused;
}

static bool is_on(void) { return gateway_link_power_read() == GATEWAY_LINK_POWER_ON; }

static bool is_off(void) { return gateway_link_power_read() == GATEWAY_LINK_POWER_OFF; }

static bool is_known(void) { return gateway_link_power_read() != GATEWAY_LINK_POWER_UNKNOWN; }

static bool wait_for(bool (*condition)(void), int seconds)
{
    const int64_t end = esp_timer_get_time() + seconds * 1000000LL;
    while (!condition()) {
        if (esp_timer_get_time() >= end) return false;
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
    return true;
}

/* Returns what failed, or NULL. A session from before a start of the mower cannot be used again, so the modem always restarts. */
static const char *restart_modem(void)
{
    if (!wait_for(is_known, ON_S)) return "the gateway board does not answer";
    for (int i = 0; i < OFF_TRIES && is_on(); i++) {
        gateway_link_power_key_press(OFF_PRESS_MS);
        wait_for(is_off, OFF_S);
    }
    if (!is_off()) return "the modem does not switch off";
    vTaskDelay(pdMS_TO_TICKS(1000));
    gateway_link_power_key_press(ON_PRESS_MS);
    return wait_for(is_on, ON_S) ? NULL : "the modem does not switch on";
}

static bool has_network_or_pause(void) { return pause_wanted() || modem_session_has_network(); }

static const char *go_online(void)
{
    const char *failed = restart_modem();
    if (failed) return failed;
    if (!modem_session_open()) return "no session";
    if (!wait_for(modem_session_answers, ANSWER_S)) return "the modem does not answer";
    if (!wait_for(has_network_or_pause, NETWORK_S)) return "no mobile network";
    if (pause_wanted()) return "pause";
    if (!modem_session_connect(CONNECT_MS)) return "no connection";
    for (int i = 0; i < REACH_TRIES; i++) {
        if (modem_session_reaches(HOST, PORT, REACH_MS)) return NULL;
    }
    return "no public host answers";
}

static void run(void *arg)
{
    for (;;) {
        while (!leave_pause()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        const int64_t start = esp_timer_get_time();
        const char *failed = go_online();
        if (!failed) {
            s_online = true;
            ESP_LOGI(TAG, "online after %d s, %s is reached by its name", (int)((esp_timer_get_time() - start) / 1000000), HOST);
            while (modem_session_is_connected() && !pause_wanted()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));
            s_online = false;
        }
        const bool pause = pause_wanted();
        if (pause) ESP_LOGI(TAG, "pause");
        else ESP_LOGW(TAG, "offline: %s", failed ? failed : "the connection ended");
        /* The next user of the modem needs it in command mode. */
        if (!modem_session_close() && pause) restart_modem();
        if (failed && !pause) vTaskDelay(pdMS_TO_TICKS(AGAIN_S * 1000));
    }
}

esp_err_t internet_start_init(unsigned priority, uint32_t stack_size, unsigned modem_priority, uint32_t modem_stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = gateway_link_power_init();
    if (err == ESP_OK) err = gateway_link_power_key_init();
    if (err == ESP_OK) err = modem_session_init(modem_priority, modem_stack_size);
    if (err != ESP_OK) return err;
    return xTaskCreate(run, "internet", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t internet_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

bool internet_is_online(void) { return s_online; }

esp_err_t internet_pause_init(void) { return internet_init(); }

void internet_pause_begin(void)
{
    portENTER_CRITICAL(&s_lock);
    s_pause_wanted = true;
    portEXIT_CRITICAL(&s_lock);
}

bool internet_pause_ready(void)
{
    portENTER_CRITICAL(&s_lock);
    const bool ready = s_paused && s_pause_wanted;
    portEXIT_CRITICAL(&s_lock);
    return ready;
}

void internet_pause_end(void)
{
    portENTER_CRITICAL(&s_lock);
    s_pause_wanted = false;
    portEXIT_CRITICAL(&s_lock);
}
