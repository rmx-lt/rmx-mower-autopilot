#include <stdatomic.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "gateway_link_radio.h"
#include "gateway_link_radio_state.h"
#include "internet.h"
#include "internet_motors.h"
#include "internet_pause.h"
#include "internet_start.h"
#include "modem_session.h"
#include "network_time.h"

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
#define CHECK_S 60
#define CHECK_TRIES 2
#define AGAIN_S 10 /* doubles after each failure */
#define AGAIN_MAX_S 300
#define POLL_MS 100

static const char *TAG = "internet";
static TaskHandle_t s_task;
static atomic_bool s_motors_run;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static bool s_pause_wanted, s_paused;
static internet_status_t s_status; /* without the seconds and the bytes */
static int64_t s_since;

/* Of the task */
static const char s_no_network[] = "no mobile network";
static bool s_open; /* a session, that must be closed */
static bool s_quiet; /* the modem starts with its radio off */
static int s_failures;
static gateway_link_power_t s_power;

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

static void show(bool online, const char *error)
{
    portENTER_CRITICAL(&s_lock);
    if (online != s_status.online) s_since = esp_timer_get_time();
    s_status = (internet_status_t){.online = online, .signal_dbm = online ? s_status.signal_dbm : 0, .error = error};
    portEXIT_CRITICAL(&s_lock);
}

static void read_signal(void)
{
    const int dbm = modem_session_signal();
    portENTER_CRITICAL(&s_lock);
    s_status.signal_dbm = dbm;
    portEXIT_CRITICAL(&s_lock);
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

static void wait_for_motors(bool (*or_condition)(void))
{
    if (!s_motors_run || or_condition()) return;
    const char *before = s_status.error;
    show(false, "waits until the motors stand");
    ESP_LOGI(TAG, "the repair waits until the motors stand");
    while (s_motors_run && !or_condition()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    show(false, before);
}

static bool is_on_and_free(void)
{
    wait_for_motors(is_off);
    return is_on();
}

/* The radio disturbs the I2C bus of the motors when the modem joins the network or leaves it. So the modem starts with its radio
 * off, and joins the network when the motors stand. A radio that a test switched off stays off.
 * Returns what failed, or NULL. A session from before a start of the mower cannot be used again, so the modem always restarts. */
static const char *restart_modem(void)
{
    if (!wait_for(is_known, ON_S)) return "the gateway board does not answer";
    for (int i = 0; i < OFF_TRIES && is_on_and_free(); i++) {
        gateway_link_power_key_press(OFF_PRESS_MS);
        wait_for(is_off, OFF_S);
    }
    if (!is_off()) return "the modem does not switch off";
    vTaskDelay(pdMS_TO_TICKS(1000));
    if (!s_quiet && gateway_link_radio_state_read()) {
        s_quiet = true;
        gateway_link_radio_set(false);
    }
    gateway_link_power_key_press(ON_PRESS_MS);
    return wait_for(is_on, ON_S) ? NULL : "the modem does not switch on";
}

static bool must_stop(void) { return pause_wanted() || is_off(); }

/* After an early end, the modem restarts anyway. */
static void join_network(void)
{
    wait_for_motors(must_stop);
    if (!s_quiet || must_stop()) return;
    gateway_link_radio_set(true);
    s_quiet = false;
}

static bool has_network_or_must_stop(void) { return must_stop() || modem_session_has_network(); }

static bool is_reached(int tries)
{
    while (tries-- > 0) {
        if (modem_session_reaches(HOST, PORT, REACH_MS)) return true;
        vTaskDelay(pdMS_TO_TICKS(1000)); /* a failure can come at once */
    }
    return false;
}

static int again_s(void) { return s_failures < 5 ? AGAIN_S << s_failures : AGAIN_MAX_S; }

/* The growing time is spent with the modem on, so the mower is online soon after the signal is back. */
static const char *connect(void)
{
    if (!wait_for(has_network_or_must_stop, NETWORK_S + again_s())) return s_no_network;
    if (pause_wanted()) return "pause";
    if (is_off()) return "the modem is off";
    if (!modem_session_connect(CONNECT_MS)) return "no connection";
    return is_reached(REACH_TRIES) ? NULL : "no public host answers";
}

static const char *start(void)
{
    const char *failed = restart_modem();
    if (failed) return failed;
    s_open = true;
    if (!modem_session_open()) return "no session";
    if (!wait_for(modem_session_answers, ANSWER_S)) return "the modem does not answer";
    join_network();
    return connect();
}

/* Returns why the connection cannot be used any more. */
static const char *watch(void)
{
    int64_t checked = esp_timer_get_time();
    network_time_ask();
    read_signal();
    for (;;) {
        if (pause_wanted()) return "pause";
        if (is_off()) return "the modem is off";
        if (!modem_session_is_connected()) return "the connection ended";
        if (esp_timer_get_time() - checked >= CHECK_S * 1000000LL) {
            if (!is_reached(CHECK_TRIES)) return "the connection carries no data";
            read_signal();
            checked = esp_timer_get_time();
        }
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

/* The next user of the modem needs it in command mode. */
static void close_session(void)
{
    const bool usable = !s_open || modem_session_close();
    s_open = false;
    if (!usable && pause_wanted()) restart_modem();
}

/* A gateway board or a modem that comes back ends the wait. */
static bool has_changed(void) { return pause_wanted() || gateway_link_power_read() != s_power; }

static void run(void *arg)
{
    int64_t offline = esp_timer_get_time();
    if (wait_for(is_known, ON_S)) gateway_link_radio_set(true); /* a test before this start can leave it off */
    for (;;) {
        while (!leave_pause()) vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        const bool again = s_open;
        const char *failed = again ? connect() : start();
        const bool was_online = !failed;
        if (was_online) {
            ESP_LOGI(TAG, "online after %d s, %s is reached by its name", (int)((esp_timer_get_time() - offline) / 1000000), HOST);
            s_failures = 0;
            show(true, NULL);
            failed = watch();
            offline = esp_timer_get_time();
        }
        const bool pause = pause_wanted();
        show(false, pause ? "the test of the modem runs" : failed);
        if (pause) ESP_LOGI(TAG, "pause");
        else ESP_LOGW(TAG, "offline: %s", failed);
        if (was_online && !pause && !is_off()) continue; /* the same session first */
        close_session();
        if (was_online || again || pause) continue;
        s_power = gateway_link_power_read();
        if (failed != s_no_network) wait_for(has_changed, again_s());
        s_failures++;
    }
}

esp_err_t internet_start_init(unsigned priority, uint32_t stack_size, unsigned modem_priority, uint32_t modem_stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = gateway_link_power_init();
    if (err == ESP_OK) err = gateway_link_power_key_init();
    if (err == ESP_OK) err = gateway_link_radio_init();
    if (err == ESP_OK) err = gateway_link_radio_state_init();
    if (err == ESP_OK) err = modem_session_init(modem_priority, modem_stack_size);
    if (err == ESP_OK) err = network_time_init();
    if (err != ESP_OK) return err;
    s_since = esp_timer_get_time();
    return xTaskCreate(run, "internet", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t internet_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

void internet_read(internet_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_status;
    out->seconds = (esp_timer_get_time() - s_since) / 1000000;
    portEXIT_CRITICAL(&s_lock);
    modem_session_count(&out->sent, &out->received);
}

esp_err_t internet_motors_init(void) { return internet_init(); }

void internet_motors_set(bool running) { s_motors_run = running; }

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
