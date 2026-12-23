#include "broker_session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_system.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mqtt_client.h"

#define BROKER "mqtts://mqtt.rmx.lt:8884"
#define SERVER_STATUS "mower/status/server"
#define KEEP_ALIVE_S 15
#define WAIT_MS 20000
#define TOPIC_SIZE 112
#define MAX_RECEIVED (4096 + 256) /* the longest message of the contract with its topic */
/* The connection takes about 68 KB while it opens. The rest is for a new connection of the direct link, which needs 80 KB. */
#define MEMORY_NEEDED 148000

typedef struct {
    esp_mqtt_client_handle_t client;
    broker_session_note_t note;
    broker_session_receive_t receive;
    bool connected, refused;
    int subscription; /* its message id */
    char name[]; /* of the mower */
} session_t;

static const char *TAG = "server";
static const char *const s_topics[] = {"cmd", "fw/chunk", "fw/res"}; /* that the mower reads, after mower/<name>/ */
#define TOPICS (int)(sizeof s_topics / sizeof *s_topics)
static session_t *s_session;
static int (*s_verify)(void *, mbedtls_x509_crt *, int, uint32_t *); /* the check of ESP-IDF against the stored root certificates */
static uint32_t s_wrong; /* of the certificates of the broker */
static bool s_accepted;

/* Comes for each certificate of the chain, and for the one of the broker last. */
static int check(void *context, mbedtls_x509_crt *certificate, int depth, uint32_t *flags)
{
    const int result = s_verify(context, certificate, depth, flags);
    s_wrong |= *flags;
    if (depth == 0) s_accepted = result == 0 && !s_wrong;
    return result;
}

static esp_err_t attach_roots(void *config)
{
    mbedtls_ssl_config *ssl = config;
    const esp_err_t err = esp_crt_bundle_attach(config);
    if (err != ESP_OK) return err;
    s_verify = ssl->MBEDTLS_PRIVATE(f_vrfy);
    s_wrong = 0;
    mbedtls_ssl_conf_verify(ssl, check, ssl->MBEDTLS_PRIVATE(p_vrfy));
    return ESP_OK;
}

static bool publish(const char *end, const char *text, bool keep)
{
    char topic[TOPIC_SIZE];
    snprintf(topic, sizeof topic, "mower/%s/%s", s_session->name, end);
    return esp_mqtt_client_publish(s_session->client, topic, text, 0, 1, keep) >= 0;
}

static void subscribe(void)
{
    char topic[TOPICS][TOPIC_SIZE];
    esp_mqtt_topic_t list[TOPICS];
    for (int i = 0; i < TOPICS; i++) {
        snprintf(topic[i], sizeof topic[i], "mower/%s/%s", s_session->name, s_topics[i]);
        list[i] = (esp_mqtt_topic_t){.filter = topic[i], .qos = 1};
    }
    s_session->subscription = esp_mqtt_client_subscribe_multiple(s_session->client, list, TOPICS);
}

/* The broker answers with one code for each topic. From 0x80 on, it refuses the topic. */
static void take_subscription(const esp_mqtt_event_t *event)
{
    if (event->msg_id != s_session->subscription || event->data_len != TOPICS) return;
    for (int i = 0; i < TOPICS; i++) {
        if ((uint8_t)event->data[i] < 0x80) continue;
        ESP_LOGE(TAG, "the broker refuses the topic %s", s_topics[i]);
        return;
    }
    s_session->note(BROKER_SESSION_SUBSCRIBED);
}

/* A message that the broker kept is old: it must not run at each login. */
static void take_message(const esp_mqtt_event_t *event)
{
    char topic[TOPIC_SIZE];
    for (int i = 0; !event->retain && i < TOPICS; i++) {
        const int length = snprintf(topic, sizeof topic, "mower/%s/%s", s_session->name, s_topics[i]);
        if (event->topic_len != length || memcmp(event->topic, topic, length) != 0) continue;
        const bool whole = event->data && event->data_len == event->total_data_len;
        s_session->receive(s_topics[i], whole ? event->data : "", whole ? event->data_len : 0);
    }
}

static void hear(const esp_mqtt_event_t *event)
{
    if (event->topic_len != (int)strlen(SERVER_STATUS) || memcmp(event->topic, SERVER_STATUS, event->topic_len) != 0) return;
    const bool online = event->total_data_len == 6 && event->data_len == 6 && memcmp(event->data, "online", 6) == 0;
    s_session->note(online ? BROKER_SESSION_SERVER_ONLINE : BROKER_SESSION_SERVER_OFFLINE);
}

/* The broker closes the connection right after its alert. When the mower still writes at that moment, it gets a reset and never reads the alert.
 * code: of mbedTLS, without its sign */
static bool is_refusal(int code) { return code == -MBEDTLS_ERR_SSL_FATAL_ALERT_MESSAGE || code == -MBEDTLS_ERR_NET_CONN_RESET; }

static void take_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    const esp_mqtt_event_t *event = data;
    switch (id) {
    case MQTT_EVENT_CONNECTED:
        s_session->connected = true;
        subscribe(); /* first: the server can send as soon as it sees the mower */
        publish("status", "online", true);
        esp_mqtt_client_subscribe_single(event->client, SERVER_STATUS, 1);
        s_session->note(BROKER_SESSION_CONNECTED);
        break;
    case MQTT_EVENT_SUBSCRIBED: take_subscription(event); break;
    case MQTT_EVENT_DATA:
        hear(event);
        take_message(event);
        break;
    case MQTT_EVENT_ERROR:
        s_session->refused = !s_session->connected && s_accepted && event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT &&
                             is_refusal(event->error_handle->esp_tls_stack_err);
        break;
    case MQTT_EVENT_DISCONNECTED:
        s_session->connected = false;
        s_session->note(s_session->refused ? BROKER_SESSION_REFUSED : BROKER_SESSION_ENDED);
        break;
    default: break;
    }
}

bool broker_session_open(const char *name, const char *certificate, const char *key, unsigned priority, uint32_t stack_size, broker_session_note_t note, broker_session_receive_t receive)
{
    if (s_session || esp_get_free_heap_size() < MEMORY_NEEDED) return false;
    session_t *session = calloc(1, sizeof *session + strlen(name) + 1);
    if (!session) return false;
    session->note = note;
    session->receive = receive;
    strcpy(session->name, name);
    char topic[TOPIC_SIZE];
    snprintf(topic, sizeof topic, "mower/%s/status", name);
    const esp_mqtt_client_config_t config = {
        .broker.address.uri = BROKER,
        .broker.verification.crt_bundle_attach = attach_roots,
        .credentials.username = name,
        .credentials.client_id = name,
        .credentials.authentication.certificate = certificate,
        .credentials.authentication.key = key,
        .session.keepalive = KEEP_ALIVE_S,
        .session.last_will = {.topic = topic, .msg = "offline", .qos = 1, .retain = 1},
        .network.disable_auto_reconnect = true, /* the certificate can be a new one the next time */
        .network.timeout_ms = WAIT_MS,
        .task.priority = priority,
        .task.stack_size = stack_size,
        .buffer.size = MAX_RECEIVED,
        .buffer.out_size = 2048,
    };
    s_accepted = false;
    session->client = esp_mqtt_client_init(&config);
    s_session = session;
    if (session->client && esp_mqtt_client_register_event(session->client, ESP_EVENT_ANY_ID, take_event, NULL) == ESP_OK &&
        esp_mqtt_client_start(session->client) == ESP_OK) return true;
    ESP_LOGE(TAG, "the connection cannot start");
    if (session->client) esp_mqtt_client_destroy(session->client);
    s_session = NULL;
    free(session);
    return false;
}

bool broker_session_publish(const char *end, const char *text, bool keep) { return s_session && s_session->connected && publish(end, text, keep); }

void broker_session_close(void)
{
    if (!s_session) return;
    if (s_session->connected) publish("status", "offline", true); /* the broker keeps the last will to itself after a goodbye */
    esp_mqtt_client_stop(s_session->client);
    esp_mqtt_client_destroy(s_session->client);
    free(s_session);
    s_session = NULL;
}
