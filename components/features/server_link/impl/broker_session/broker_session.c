#include "broker_session.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "connection_memory_part.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "mbedtls/net_sockets.h"
#include "mbedtls/ssl.h"
#include "mqtt_client.h"

#define BROKER "mqtts://mqtt.rmx.lt:8884"
#define SERVER_STATUS "mower/status/server"
#define KEEP_ALIVE_S 15
#define WAIT_MS 20000
#define TOPIC_SIZE 112
#define CONFIRMED 32 /* messages in 0.1 s */
#define DELIVERY_US 40000000 /* esp-mqtt gives up after 30 s, and it tells nobody */
#define COUNTED_TOPICS 32 /* the contract has 28 for one mower, with 10 parts of the catalogue */
#define MAX_RECEIVED (4096 + 256) /* the longest message of the contract with its topic */

typedef struct {
    esp_mqtt_client_handle_t client;
    broker_session_note_t note;
    broker_session_receive_t receive;
    bool connected, refused;
    int subscription; /* its message id */
    char name[]; /* of the mower */
} session_t;

static const char *TAG = "server";
/* That the mower reads, after mower/<name>/. A lost command comes again, and a lost setpoint must not. */
static const struct { const char *end; int qos; } s_topics[] = {{"cmd", 1}, {"fw/chunk", 1}, {"fw/res", 1}, {"drive", 0}, {"crash/req", 1}, {"crash/done", 1}};
#define TOPICS (int)(sizeof s_topics / sizeof *s_topics)
#define UPDATE_TOPICS 3 /* the first ones: without them, a new firmware cannot bring the next one */
static session_t *s_session;
static int (*s_verify)(void *, mbedtls_x509_crt *, int, uint32_t *); /* the check of ESP-IDF against the stored root certificates */
static uint32_t s_wrong; /* of the certificates of the broker */
static bool s_accepted;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next five */
static unsigned s_number; /* of the session */
static int s_confirmed[CONFIRMED];
static unsigned s_next_confirmed;
static struct { char topic[24]; uint32_t up, down; } s_used[COUNTED_TOPICS];
static unsigned s_topics_used;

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

/* Whole packets: one byte, the size in 7 bits per byte, the topic with its size, the number of a message with QoS 1, and the text. */
static void count(const char *end, bool up, size_t topic, int qos, size_t text)
{
    size_t bytes = 2 + topic + (qos ? 2 : 0) + text;
    for (size_t rest = bytes >> 7; rest; rest >>= 7) bytes++;
    bytes += 2;
    portENTER_CRITICAL(&s_lock);
    unsigned i = 0;
    while (i < s_topics_used && strcmp(s_used[i].topic, end) != 0) i++;
    if (i == s_topics_used && i < COUNTED_TOPICS) {
        strlcpy(s_used[i].topic, end, sizeof s_used[i].topic);
        s_topics_used++;
    }
    if (i < COUNTED_TOPICS) *(up ? &s_used[i].up : &s_used[i].down) += bytes;
    portEXIT_CRITICAL(&s_lock);
}

/* Returns the number of the message, or a negative one. */
static int send(const char *end, const void *data, size_t size, int qos, bool keep)
{
    char topic[TOPIC_SIZE];
    snprintf(topic, sizeof topic, "mower/%s/%s", s_session->name, end);
    const int id = esp_mqtt_client_publish(s_session->client, topic, data, size, qos, keep);
    if (id >= 0) count(end, true, strlen(topic), qos, size);
    return id;
}

static bool publish(const char *end, const char *text, int qos, bool keep) { return send(end, text, strlen(text), qos, keep) >= 0; }

static void confirm(int id)
{
    portENTER_CRITICAL(&s_lock);
    s_confirmed[s_next_confirmed++ % CONFIRMED] = id;
    portEXIT_CRITICAL(&s_lock);
}

static void subscribe(void)
{
    char topic[TOPICS][TOPIC_SIZE];
    esp_mqtt_topic_t list[TOPICS];
    for (int i = 0; i < TOPICS; i++) {
        snprintf(topic[i], sizeof topic[i], "mower/%s/%s", s_session->name, s_topics[i].end);
        list[i] = (esp_mqtt_topic_t){.filter = topic[i], .qos = s_topics[i].qos};
    }
    s_session->subscription = esp_mqtt_client_subscribe_multiple(s_session->client, list, TOPICS);
}

/* The broker answers with one code for each topic. From 0x80 on, it refuses the topic. */
static void take_subscription(const esp_mqtt_event_t *event)
{
    if (event->msg_id != s_session->subscription || event->data_len != TOPICS) return;
    for (int i = 0; i < TOPICS; i++) {
        if ((uint8_t)event->data[i] < 0x80) continue;
        ESP_LOGE(TAG, "the broker refuses the topic %s", s_topics[i].end);
        if (i < UPDATE_TOPICS) return;
    }
    s_session->note(BROKER_SESSION_SUBSCRIBED);
}

/* A message that the broker kept is old: it must not run at each login. */
static void take_message(const esp_mqtt_event_t *event)
{
    char topic[TOPIC_SIZE];
    for (int i = 0; !event->retain && i < TOPICS; i++) {
        const int length = snprintf(topic, sizeof topic, "mower/%s/%s", s_session->name, s_topics[i].end);
        if (event->topic_len != length || memcmp(event->topic, topic, length) != 0) continue;
        count(s_topics[i].end, false, length, event->qos, event->total_data_len);
        const bool whole = event->data && event->data_len == event->total_data_len;
        s_session->receive(s_topics[i].end, whole ? event->data : "", whole ? event->data_len : 0);
    }
}

static void hear(const esp_mqtt_event_t *event)
{
    if (event->topic_len != (int)strlen(SERVER_STATUS) || memcmp(event->topic, SERVER_STATUS, event->topic_len) != 0) return;
    count(SERVER_STATUS, false, event->topic_len, event->qos, event->total_data_len);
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
        connection_memory_part_release(CONNECTION_MEMORY_LOGIN);
        s_session->connected = true;
        subscribe(); /* first: the server can send as soon as it sees the mower */
        publish("status", "online", 1, true);
        esp_mqtt_client_subscribe_single(event->client, SERVER_STATUS, 1);
        s_session->note(BROKER_SESSION_CONNECTED);
        break;
    case MQTT_EVENT_SUBSCRIBED: take_subscription(event); break;
    case MQTT_EVENT_DATA:
        hear(event);
        take_message(event);
        break;
    case MQTT_EVENT_PUBLISHED: confirm(event->msg_id); break;
    case MQTT_EVENT_ERROR:
        s_session->refused = !s_session->connected && s_accepted && event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT &&
                             is_refusal(event->error_handle->esp_tls_stack_err);
        break;
    case MQTT_EVENT_DISCONNECTED:
        connection_memory_part_release(CONNECTION_MEMORY_LOGIN); /* it is gone before the login too */
        s_session->connected = false;
        s_session->note(s_session->refused ? BROKER_SESSION_REFUSED : BROKER_SESSION_ENDED);
        break;
    default: break;
    }
}

static bool start(const char *name, const char *certificate, const char *key, unsigned priority, uint32_t stack_size, broker_session_note_t note, broker_session_receive_t receive)
{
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
    portENTER_CRITICAL(&s_lock);
    s_number++;
    memset(s_confirmed, 0, sizeof s_confirmed); /* a new client counts from 1 again */
    portEXIT_CRITICAL(&s_lock);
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

bool broker_session_open(const char *name, const char *certificate, const char *key, unsigned priority, uint32_t stack_size, broker_session_note_t note, broker_session_receive_t receive)
{
    if (s_session || connection_memory_init() != ESP_OK || !connection_memory_part_take(CONNECTION_MEMORY_LOGIN)) return false;
    if (start(name, certificate, key, priority, stack_size, note, receive)) return true;
    connection_memory_part_release(CONNECTION_MEMORY_LOGIN);
    return false;
}

bool broker_session_publish(const char *end, const char *text, bool keep) { return s_session && s_session->connected && publish(end, text, 1, keep); }

bool broker_session_tell(const char *end, const char *text) { return s_session && s_session->connected && publish(end, text, 0, false); }

bool broker_session_deliver(const char *end, const void *data, size_t size, broker_session_delivery_t *out)
{
    if (!s_session || !s_session->connected) return false;
    *out = (broker_session_delivery_t){s_number, send(end, data, size, 1, false), esp_timer_get_time()};
    return out->id > 0;
}

broker_session_delivery_state_t broker_session_look(const broker_session_delivery_t *delivery)
{
    if (!s_session || !s_session->connected || delivery->session != s_number) return BROKER_SESSION_LOST;
    bool confirmed = false;
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < CONFIRMED; i++) if (s_confirmed[i] == delivery->id) confirmed = true;
    portEXIT_CRITICAL(&s_lock);
    if (confirmed) return BROKER_SESSION_DELIVERED;
    return esp_timer_get_time() - delivery->sent_us > DELIVERY_US ? BROKER_SESSION_LOST : BROKER_SESSION_WAITING;
}

bool broker_session_is_idle(void) { return s_session && esp_mqtt_client_get_outbox_size(s_session->client) == 0; }

bool broker_session_count(unsigned n, const char **topic, uint32_t *up, uint32_t *down)
{
    portENTER_CRITICAL(&s_lock);
    const bool used = n < s_topics_used;
    if (used) {
        *topic = s_used[n].topic;
        *up = s_used[n].up;
        *down = s_used[n].down;
    }
    portEXIT_CRITICAL(&s_lock);
    return used;
}

void broker_session_close(void)
{
    if (!s_session) return;
    if (s_session->connected) publish("status", "offline", 1, true); /* the broker keeps the last will to itself after a goodbye */
    esp_mqtt_client_stop(s_session->client);
    esp_mqtt_client_destroy(s_session->client);
    free(s_session);
    s_session = NULL;
    connection_memory_part_release(CONNECTION_MEMORY_LOGIN);
}
