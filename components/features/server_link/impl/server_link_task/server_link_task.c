#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "broker_session.h"
#include "certificate_login.h"
#include "control.h"
#include "control_catalogue.h"
#include "control_connection.h"
#include "control_receive.h"
#include "enrollment_login.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "internet.h"
#include "internet_clock.h"
#include "server_link.h"
#include "server_link_start.h"
#include "server_state.h"
#include "update_link.h"

#define TICK_MS 100
#define WAITING_MESSAGES 16

typedef struct {
    const char *end; /* of the topic */
    char *text;      /* from malloc */
} message_t;

static const char *TAG = "server";
static TaskHandle_t s_task;
static unsigned s_mqtt_priority;
static uint32_t s_mqtt_stack;
static QueueHandle_t s_messages; /* of message_t. When an answer is lost, the server sends the command again. A lost request is repeated */
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next five */
static server_state_t s_state;
static const char *s_missing = "it starts"; /* what the login needs. NULL: nothing */
static char *s_report; /* the newest state of the mower, not sent yet */
static bool s_report_missed;
static char *s_telemetry; /* the newest, not sent yet */

static server_state_t read_state(void)
{
    portENTER_CRITICAL(&s_lock);
    const server_state_t state = s_state;
    portEXIT_CRITICAL(&s_lock);
    return state;
}

/* The next five come from other tasks, and they return at once. */

static void take_note(broker_session_event_t event)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    switch (event) {
    case BROKER_SESSION_CONNECTED: server_state_connect(&s_state, now); break;
    case BROKER_SESSION_SUBSCRIBED: server_state_subscribe(&s_state); break;
    case BROKER_SESSION_SERVER_ONLINE: server_state_hear(&s_state, true, now); break;
    case BROKER_SESSION_SERVER_OFFLINE: server_state_hear(&s_state, false, now); break;
    case BROKER_SESSION_REFUSED: server_state_end(&s_state, true, now); break;
    case BROKER_SESSION_ENDED: server_state_end(&s_state, false, now); break;
    }
    portEXIT_CRITICAL(&s_lock);
    if (event == BROKER_SESSION_CONNECTED) enrollment_login_worked();
    if (event == BROKER_SESSION_REFUSED) enrollment_login_refused();
}

/* Only this task writes to the connection, because it also closes it. */
static bool pass_on(const char *end, const char *json)
{
    const message_t message = {end, strdup(json)};
    if (message.text && xQueueSend(s_messages, &message, 0) == pdTRUE) return true;
    free(message.text);
    return false;
}

static bool take_request(const char *json) { return pass_on("fw/req", json); }

static void take_newest(char **place, const char *json, bool *missed)
{
    char *text = strdup(json);
    portENTER_CRITICAL(&s_lock);
    char *old = *place;
    *place = text;
    if (missed) *missed = !text;
    portEXIT_CRITICAL(&s_lock);
    free(old);
}

/* shortcut: events do not go to the server, until issue 92 */
static void take_message(const char *type, const char *json)
{
    if (strcmp(type, "cmd/ack") == 0) pass_on("cmd/ack", json);
    if (strcmp(type, "state") == 0) take_newest(&s_report, json, &s_report_missed);
    if (strcmp(type, "telemetry") == 0) take_newest(&s_telemetry, json, NULL);
}

static char *take_out(char **place)
{
    portENTER_CRITICAL(&s_lock);
    char *text = *place;
    *place = NULL;
    portEXIT_CRITICAL(&s_lock);
    return text;
}

/* A stop does not wait for this task, which can hang on a dead line. */
static void take_data(const char *type, const char *data, size_t size)
{
    if (strcmp(type, "fw/chunk") == 0) {
        update_link_receive_chunk(data, size);
        return;
    }
    char *text = calloc(1, size + 1);
    if (!text) return;
    memcpy(text, data, size);
    if (strcmp(type, "fw/res") == 0) update_link_receive_error(text);
    else control_receive_message(CONTROL_SERVER, type, text);
    free(text);
}

static const char *find_missing(void)
{
    internet_status_t internet;
    internet_read(&internet);
    double now;
    if (!internet.online) return "no internet";
    if (!internet_clock_read(&now)) return "the time is not known";
    if (certificate_login_until() <= now) return "no login certificate";
    return NULL;
}

/* Returns what is missing, or NULL. */
static const char *open_session(certificate_login_t *login)
{
    if (!certificate_login_read(login)) return "the login certificate is not readable";
    if (broker_session_open(login->name, login->certificate, login->key, s_mqtt_priority, s_mqtt_stack, take_note, take_data)) return NULL;
    certificate_login_free(login);
    return "not enough memory";
}

/* Opens and closes the connection. */
static void keep_session(void)
{
    static certificate_login_t login; /* only until the login is over */
    static unsigned count;
    static bool open;
    static const char *trouble, *missed;
    const char *missing = find_missing();
    const unsigned stored = certificate_login_count(); /* read once: a certificate that comes after this counts in the next round */
    const bool new_certificate = count != stored;
    server_state_t state = read_state();
    if (open && (missing || new_certificate || !state.open)) {
        broker_session_close();
        take_note(BROKER_SESSION_ENDED);
        open = false;
    }
    if (!open || state.connected) certificate_login_free(&login);
    count = stored;
    portENTER_CRITICAL(&s_lock);
    if (new_certificate || (missed && !missing)) server_state_hurry(&s_state);
    state = s_state;
    const bool try = !open && !missing && server_state_is_due(&state, esp_timer_get_time());
    if (try) server_state_open(&s_state);
    portEXIT_CRITICAL(&s_lock);
    missed = missing;
    if (try) {
        trouble = open_session(&login);
        open = !trouble;
        if (trouble) take_note(BROKER_SESSION_ENDED);
    }
    portENTER_CRITICAL(&s_lock);
    s_missing = missing ? missing : trouble;
    portEXIT_CRITICAL(&s_lock);
}

/* A new firmware stays after its first open link, so the link must be able to bring the next one. */
static void join_update(bool ready)
{
    static bool joined;
    if (ready == joined) return;
    joined = ready;
    if (ready) update_link_open(take_request);
    else update_link_close();
}

/* One part at a time, so that the parts do not fill the memory and an answer waits for one part at most. */
static void send_catalogue(unsigned *part)
{
    const char *name = control_catalogue_part(*part);
    if (!name || !broker_session_is_idle()) return;
    char topic[40], *text = control_catalogue_write(*part);
    snprintf(topic, sizeof topic, "metrics/%s", name);
    if (text && broker_session_publish(topic, text, true)) ++*part;
    free(text);
}

/* Control sends the state at each start of the link, and then each change. */
static void follow_link(void)
{
    static unsigned links, part;
    static bool open;
    const server_state_t state = read_state();
    portENTER_CRITICAL(&s_lock);
    const bool missed = s_report_missed;
    s_report_missed = false;
    portEXIT_CRITICAL(&s_lock);
    if (state.links != links || (open && missed)) {
        if (state.links != links) ESP_LOGI(TAG, "online");
        if (state.links != links) part = 0;
        links = state.links;
        open = true;
        control_open(CONTROL_SERVER, take_message, NULL);
    } else if (open && server_state_is_lost(&state, esp_timer_get_time())) {
        ESP_LOGW(TAG, "lost");
        open = false;
        control_close(CONTROL_SERVER);
    }
    join_update(server_state_is_ready(&state));
    if (!server_state_is_up(&state)) return;
    message_t message;
    while (xQueueReceive(s_messages, &message, 0) == pdTRUE) {
        broker_session_publish(message.end, message.text, false);
        free(message.text);
    }
    char *report = take_out(&s_report);
    if (report && !broker_session_publish("state", report, true)) {
        portENTER_CRITICAL(&s_lock);
        s_report_missed = true;
        portEXIT_CRITICAL(&s_lock);
    }
    free(report);
    char *telemetry = take_out(&s_telemetry);
    if (telemetry) broker_session_tell("telemetry", telemetry);
    free(telemetry);
    send_catalogue(&part);
}

static void tell_condition(control_connection_t *out)
{
    server_link_status_t now;
    server_link_read(&now);
    *out = (control_connection_t){.up = now.online, .seconds = now.seconds, .error = now.error, .count = broker_session_count};
}

static void run(void *arg)
{
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        keep_session();
        follow_link();
    }
}

esp_err_t server_link_start_init(unsigned priority, uint32_t stack_size, unsigned mqtt_priority, uint32_t mqtt_stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = certificate_login_init();
    if (err == ESP_OK) err = control_init();
    if (err == ESP_OK) err = control_receive_init();
    if (err == ESP_OK) err = control_connection_init();
    if (err == ESP_OK) err = control_catalogue_init();
    if (err == ESP_OK) err = enrollment_login_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = internet_clock_init();
    if (err == ESP_OK) err = update_link_init();
    if (err != ESP_OK) return err;
    if (!s_messages) s_messages = xQueueCreate(WAITING_MESSAGES, sizeof(message_t));
    if (!s_messages) return ESP_ERR_NO_MEM;
    control_connection_watch(CONTROL_SERVER, tell_condition);
    s_mqtt_priority = mqtt_priority;
    s_mqtt_stack = mqtt_stack_size;
    return xTaskCreate(run, "server", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t server_link_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

void server_link_read(server_link_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    const server_state_t state = s_state;
    const char *missing = s_missing;
    portEXIT_CRITICAL(&s_lock);
    *out = (server_link_status_t){.online = server_state_is_up(&state), .seconds = (esp_timer_get_time() - state.changed_us) / 1000000};
    if (out->online) return;
    out->error = missing           ? missing
                 : state.connected ? "the mower is logged in, and the server is offline"
                 : state.refused   ? "the server refused the login"
                 : state.tried     ? "the server does not answer"
                                   : "the first login runs";
}
