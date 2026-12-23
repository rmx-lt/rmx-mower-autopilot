#include "sim_broker.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../check.h"
#include "cJSON.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "modem_session.h"
#include "mqtt_client.h"
#include "sim_gateway.h"

#define TICK_MS 10
#define LOGIN_MS 1000
#define STATUS_TOPIC "mower/status/server"

bool sim_broker_answers = true, sim_broker_refuses, sim_broker_false, sim_broker_server = true, sim_broker_kick;
int sim_broker_lost_answers;
int sim_broker_restarts, sim_broker_logins, sim_broker_refusals, sim_broker_states;

bool sim_broker_refuses_files;
const uint8_t *sim_broker_file;
size_t sim_broker_file_size;
int sim_broker_requests, sim_broker_last_part;
static char s_request[256];

static char s_name[80], s_status[16], s_state[4097], s_answers[262144], s_telemetry[262144];
int sim_broker_parts, sim_broker_telemetry_bytes;
static struct { char name[33], *text; } s_part[16];
static struct { const char *end; char *text; bool kept; } s_messages[16];
static int s_waiting;
static TaskHandle_t s_task;

struct sim_mqtt_client {
    esp_mqtt_client_config_t config;
    char name[80], will[112];
    void (*run)(void *, esp_event_base_t, int32_t, void *);
    enum { READY, LOGIN, CONNECTED, OVER } phase;
    bool subscribed, told, server, reads_commands, reads_setpoints, answered;
    int64_t since, confirmed;
};
static esp_mqtt_client_handle_t s_client;

bool sim_broker_has_mower(void) { return s_client && s_client->phase == CONNECTED; }
const char *sim_broker_name(void) { return s_name; }
const char *sim_broker_status(void) { return s_status; }
const char *sim_broker_state(void) { return s_state; }

static bool line_works(void) { return modem_session_is_connected() && !sim_internet_dead && sim_broker_answers; }

static void tell(int32_t id, int tls_error, const char *data)
{
    esp_mqtt_error_codes_t error = {.error_type = MQTT_ERROR_TYPE_TCP_TRANSPORT, .esp_tls_stack_err = tls_error};
    esp_mqtt_event_t event = {.client = s_client, .error_handle = &error};
    if (data) {
        event.topic = STATUS_TOPIC;
        event.topic_len = strlen(STATUS_TOPIC);
        event.qos = 1;
        event.data = data;
        event.data_len = event.total_data_len = strlen(data);
    }
    s_client->run(NULL, "MQTT_EVENTS", id, &event);
}

static void give(const char *end, const void *data, size_t size, bool kept)
{
    char topic[112];
    esp_mqtt_event_t event = {.client = s_client, .retain = kept, .qos = strcmp(end, "drive") != 0, .data = data, .topic = topic};
    event.topic_len = snprintf(topic, sizeof topic, "mower/%s/%s", s_client->name, end);
    event.total_data_len = size;
    /* a long message comes in pieces, and only the first one has the topic */
    for (int room = s_client->config.buffer.size - event.topic_len - 7, rest = event.total_data_len; rest > 0; rest -= event.data_len) {
        event.data_len = rest < room ? rest : room;
        s_client->run(NULL, "MQTT_EVENTS", MQTT_EVENT_DATA, &event);
        event.data += event.data_len;
        event.topic = NULL;
        event.topic_len = 0;
    }
}

/* Answers the open request with a part of the file. */
static void give_part(void)
{
    char id[65], file[129], text[200];
    if (!s_request[0]) return;
    CHECK(sscanf(s_request, "{\"request_id\":\"%64[^\"]\",\"file\":\"%128[^\"]\",\"chunk\":%d}", id, file, &sim_broker_last_part) == 3);
    s_request[0] = 0;
    if (sim_broker_file) {
        uint8_t message[SIM_PART_MAX];
        give("fw/chunk", message, write_part(message, sim_broker_file, sim_broker_file_size, id, sim_broker_last_part), false);
    } else {
        snprintf(text, sizeof text, "{\"request_id\":\"%s\",\"error\":{\"code\":\"not_found\",\"message\":\"no such file\"}}", id);
        give("fw/res", text, strlen(text), false);
    }
}

static void add(const char *end, const char *json, bool kept)
{
    CHECK(s_waiting < 16);
    s_messages[s_waiting].end = end;
    s_messages[s_waiting].text = strdup(json);
    s_messages[s_waiting++].kept = kept;
}
void sim_broker_send(const char *json, bool kept) { add("cmd", json, kept); }
void sim_broker_drive(const char *json) { add("drive", json, false); }
const char *sim_broker_answers_text(void) { return s_answers; }
void sim_broker_clear(void) { s_answers[0] = 0; }
const char *sim_broker_telemetry(void) { return s_telemetry; }
void sim_broker_clear_telemetry(void) { s_telemetry[0] = 0; }

const char *sim_broker_part(const char *name)
{
    for (int i = 0; i < 16; i++) if (s_part[i].text && strcmp(s_part[i].name, name) == 0) return s_part[i].text;
    return NULL;
}

static void keep_part(const char *name, const char *text)
{
    int i = 0;
    CHECK(strlen(name) <= 32 && strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_-") == strlen(name));
    while (i < 16 && s_part[i].text && strcmp(s_part[i].name, name) != 0) i++;
    CHECK(i < 16);
    free(s_part[i].text);
    strcpy(s_part[i].name, name);
    s_part[i].text = strdup(text);
    sim_broker_parts++;
}

static void end(void)
{
    if (s_client->phase == CONNECTED) strcpy(s_status, "offline"); /* the last will */
    s_client->phase = OVER;
    tell(MQTT_EVENT_DISCONNECTED, 0, NULL);
}

static void check_certificate(void)
{
    const char *certificate = s_client->config.credentials.authentication.certificate, *key = s_client->config.credentials.authentication.key;
    mbedtls_x509_crt chain;
    mbedtls_pk_context pair;
    mbedtls_x509_crt_init(&chain);
    mbedtls_pk_init(&pair);
    CHECK(mbedtls_x509_crt_parse(&chain, (const unsigned char *)certificate, strlen(certificate) + 1) == 0);
    CHECK(mbedtls_pk_parse_key(&pair, (const unsigned char *)key, strlen(key) + 1, NULL, 0) == 0);
    CHECK(mbedtls_pk_check_pair(&chain.pk, &pair) == 0);
    char subject[96];
    CHECK(mbedtls_x509_dn_gets(subject, sizeof subject, &chain.subject) > 3 && strcmp(subject + 3, s_client->name) == 0);
    mbedtls_x509_crt_free(&chain);
    mbedtls_pk_free(&pair);
}

static void login(void)
{
    if (!line_works()) {
        if (esp_timer_get_time() - s_client->since < s_client->config.network.timeout_ms * 1000LL) return;
        tell(MQTT_EVENT_ERROR, 0, NULL);
        end();
        return;
    }
    if (esp_timer_get_time() - s_client->since < LOGIN_MS * 1000) return;
    mbedtls_ssl_config tls;
    mbedtls_ssl_config_init(&tls);
    CHECK(s_client->config.broker.verification.crt_bundle_attach(&tls) == ESP_OK);
    uint32_t issuer = 0, own = sim_broker_false ? MBEDTLS_X509_BADCERT_CN_MISMATCH : 0;
    CHECK(tls.MBEDTLS_PRIVATE(f_vrfy)(tls.MBEDTLS_PRIVATE(p_vrfy), NULL, 1, &issuer) == 0);
    CHECK(tls.MBEDTLS_PRIVATE(f_vrfy)(tls.MBEDTLS_PRIVATE(p_vrfy), NULL, 0, &own) == 0);
    mbedtls_ssl_config_free(&tls);
    if (sim_broker_false || sim_broker_refuses) {
        sim_broker_refusals += sim_broker_refuses;
        tell(MQTT_EVENT_ERROR, sim_broker_refusals % 2 ? -MBEDTLS_ERR_NET_CONN_RESET : -MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE, NULL);
        end();
        return;
    }
    check_certificate();
    strcpy(s_name, s_client->name);
    s_client->phase = CONNECTED;
    s_client->since = esp_timer_get_time();
    sim_broker_logins++;
    sim_broker_kick = false;
    tell(MQTT_EVENT_CONNECTED, 0, NULL);
    CHECK(s_client->subscribed && s_client->reads_commands && s_client->reads_setpoints && strcmp(s_status, "online") == 0);
}

static void talk(void)
{
    if (line_works()) s_client->since = esp_timer_get_time();
    if (sim_broker_kick || esp_timer_get_time() - s_client->since > s_client->config.session.keepalive * 1500000LL) {
        sim_broker_kick = false;
        end();
    } else if (line_works()) {
        for (; sim_broker_restarts > 0; sim_broker_restarts--) {
            tell(MQTT_EVENT_DATA, 0, "offline");
            tell(MQTT_EVENT_DATA, 0, "online");
        }
        if (!s_client->told || s_client->server != sim_broker_server) tell(MQTT_EVENT_DATA, 0, sim_broker_server ? "online" : "offline");
        s_client->told = true;
        for (int i = 0; i < s_waiting; i++) {
            give(s_messages[i].end, s_messages[i].text, strlen(s_messages[i].text), s_messages[i].kept);
            free(s_messages[i].text);
        }
        s_waiting = 0;
        s_client->server = sim_broker_server;
        if (!s_client->answered) {
            const char codes[] = {1, 0, sim_broker_refuses_files ? 0x80 : 1, 1};
            esp_mqtt_event_t event = {.client = s_client, .data = codes, .data_len = sizeof codes, .total_data_len = sizeof codes, .msg_id = 7};
            s_client->answered = true;
            s_client->run(NULL, "MQTT_EVENTS", MQTT_EVENT_SUBSCRIBED, &event);
        }
        if (sim_broker_server) give_part();
    }
}

static void run(void *arg)
{
    for (;;) {
        vTaskDelay(TICK_MS);
        if (s_client && s_client->phase == LOGIN) login();
        else if (s_client && s_client->phase == CONNECTED) talk();
    }
}

esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *c)
{
    CHECK(!s_client); /* one connection at a time */
    CHECK(strcmp(c->broker.address.uri, "mqtts://mqtt.rmx.lt:8884") == 0 && c->broker.verification.crt_bundle_attach);
    CHECK(c->session.keepalive == 15 && !c->session.disable_clean_session && c->network.disable_auto_reconnect);
    CHECK(strcmp(c->credentials.username, c->credentials.client_id) == 0);
    esp_mqtt_client_handle_t client = calloc(1, sizeof *client);
    client->config = *c;
    strcpy(client->name, c->credentials.client_id);
    snprintf(client->will, sizeof client->will, "mower/%s/status", client->name);
    CHECK(strcmp(c->session.last_will.topic, client->will) == 0 && strcmp(c->session.last_will.msg, "offline") == 0);
    CHECK(c->session.last_will.qos == 1 && c->session.last_will.retain == 1);
    return s_client = client;
}

esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t client, int32_t id, void (*handler)(void *, esp_event_base_t, int32_t, void *), void *arg)
{
    client->run = handler;
    return ESP_OK;
}

esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t client)
{
    client->phase = LOGIN;
    client->since = esp_timer_get_time();
    if (!s_task) xTaskCreate(run, "mqtt_task", client->config.task.stack_size, NULL, client->config.task.priority, &s_task);
    return ESP_OK;
}

esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t client)
{
    while (client->phase == LOGIN) vTaskDelay(TICK_MS); /* the real one holds its lock during a login */
    client->phase = OVER; /* a goodbye: no last will */
    return ESP_OK;
}

esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t client)
{
    s_client = NULL;
    free(client);
    return ESP_OK;
}

int esp_mqtt_client_subscribe_multiple(esp_mqtt_client_handle_t client, const esp_mqtt_topic_t *topics, int size)
{
    static const char *const end[] = {"cmd", "drive", "fw/chunk", "fw/res"};
    CHECK(!client->subscribed && size == 4); /* the server can send at once after "online" */
    for (int i = 0; i < size; i++) {
        char expected[112];
        snprintf(expected, sizeof expected, "mower/%s/%s", client->name, end[i]);
        CHECK(strcmp(topics[i].filter, expected) == 0 && topics[i].qos == (i != 1)); /* a lost setpoint must not come again */
    }
    client->reads_commands = client->reads_setpoints = true;
    return 7;
}

int esp_mqtt_client_subscribe_single(esp_mqtt_client_handle_t client, const char *topic, int qos)
{
    CHECK(qos == 1);
    CHECK(strcmp(topic, STATUS_TOPIC) == 0);
    client->subscribed = true;
    return 1;
}

/* The broker needs some time to confirm a message. */
int esp_mqtt_client_get_outbox_size(esp_mqtt_client_handle_t client) { return esp_timer_get_time() < client->confirmed ? 100 : 0; }

int esp_mqtt_client_publish(esp_mqtt_client_handle_t client, const char *topic, const char *data, int size, int qos, int retain)
{
    if (client->phase != CONNECTED) return -1;
    if (!line_works()) {
        vTaskDelay(2000); /* as with full buffers */
        return 1;
    }
    char expected[112], answer[112], telemetry[112], part[112];
    snprintf(telemetry, sizeof telemetry, "mower/%s/telemetry", client->name);
    if (strcmp(topic, telemetry) == 0) {
        CHECK(size == 0 && qos == 0 && !retain && strlen(data) > 125 && strlen(data) <= 4096);
        CHECK(strlen(s_telemetry) + strlen(data) + 2 < sizeof s_telemetry);
        strcat(strcat(s_telemetry, data), "\n");
        sim_broker_telemetry_bytes += 1 + 2 + 2 + strlen(topic) + strlen(data);
        return 0;
    }
    client->confirmed = esp_timer_get_time() + 150000;
    const int length = snprintf(part, sizeof part, "mower/%s/metrics/", client->name);
    if (strncmp(topic, part, length) == 0) {
        CHECK(size == 0 && qos == 1 && retain && strlen(data) <= 4096);
        keep_part(topic + length, data);
        return 1;
    }
    snprintf(expected, sizeof expected, "mower/%s/state", client->name);
    snprintf(answer, sizeof answer, "mower/%s/cmd/ack", client->name);
    char request[112];
    snprintf(request, sizeof request, "mower/%s/fw/req", client->name);
    if (strcmp(topic, request) == 0) {
        CHECK(size == 0 && qos == 1 && !retain && !sim_broker_refuses_files);
        snprintf(s_request, sizeof s_request, "%s", data);
        sim_broker_requests++;
        return 1;
    }
    CHECK(size == 0 && qos == 1 && retain == (strcmp(topic, answer) != 0));
    if (strcmp(topic, client->will) == 0) {
        CHECK(strcmp(data, "online") == 0 || strcmp(data, "offline") == 0);
        CHECK(client->reads_commands);
        strcpy(s_status, data);
    } else {
        CHECK((!retain || strcmp(topic, expected) == 0) && strlen(data) <= 4096);
        cJSON *json = cJSON_Parse(data);
        CHECK(json);
        cJSON_Delete(json);
        if (!retain) {
            if (sim_broker_lost_answers > 0) sim_broker_lost_answers--;
            else CHECK(strlen(s_answers) + strlen(data) + 2 < sizeof s_answers && strcat(strcat(s_answers, data), "\n"));
            return 1;
        }
        strcpy(s_state, data);
        sim_broker_states++;
    }
    return 1;
}
