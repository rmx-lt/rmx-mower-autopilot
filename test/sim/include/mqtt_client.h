#pragma once
/* The part of espressif/mqtt that the firmware uses */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "esp_event.h"
typedef struct sim_mqtt_client *esp_mqtt_client_handle_t;
typedef enum { MQTT_EVENT_ANY = -1, MQTT_EVENT_ERROR, MQTT_EVENT_CONNECTED, MQTT_EVENT_DISCONNECTED, MQTT_EVENT_SUBSCRIBED, MQTT_EVENT_UNSUBSCRIBED, MQTT_EVENT_PUBLISHED, MQTT_EVENT_DATA } esp_mqtt_event_id_t;
typedef enum { MQTT_ERROR_TYPE_NONE, MQTT_ERROR_TYPE_TCP_TRANSPORT, MQTT_ERROR_TYPE_CONNECTION_REFUSED } esp_mqtt_error_type_t;
typedef struct { esp_err_t esp_tls_last_esp_err; int esp_tls_stack_err; esp_mqtt_error_type_t error_type; } esp_mqtt_error_codes_t;
typedef struct {
    esp_mqtt_client_handle_t client;
    const char *data, *topic;
    int data_len, total_data_len, topic_len, qos, msg_id;
    bool retain;
    esp_mqtt_error_codes_t *error_handle;
} esp_mqtt_event_t;
typedef struct {
    struct {
        struct { const char *uri; } address;
        struct { esp_err_t (*crt_bundle_attach)(void *config); } verification;
    } broker;
    struct {
        const char *username, *client_id;
        struct { const char *certificate, *key; } authentication;
    } credentials;
    struct {
        struct { const char *topic, *msg; int qos, retain; } last_will;
        bool disable_clean_session;
        int keepalive;
    } session;
    struct { int timeout_ms; bool disable_auto_reconnect; } network;
    struct { int priority, stack_size; } task;
    struct { int size, out_size; } buffer;
} esp_mqtt_client_config_t;
esp_mqtt_client_handle_t esp_mqtt_client_init(const esp_mqtt_client_config_t *config);
esp_err_t esp_mqtt_client_register_event(esp_mqtt_client_handle_t client, int32_t id, void (*run)(void *, esp_event_base_t, int32_t, void *), void *arg);
esp_err_t esp_mqtt_client_start(esp_mqtt_client_handle_t client);
esp_err_t esp_mqtt_client_stop(esp_mqtt_client_handle_t client);
esp_err_t esp_mqtt_client_destroy(esp_mqtt_client_handle_t client);
typedef struct { const char *filter; int qos; } esp_mqtt_topic_t;
int esp_mqtt_client_subscribe_multiple(esp_mqtt_client_handle_t client, const esp_mqtt_topic_t *topics, int size);
int esp_mqtt_client_get_outbox_size(esp_mqtt_client_handle_t client);
int esp_mqtt_client_subscribe_single(esp_mqtt_client_handle_t client, const char *topic, int qos);
int esp_mqtt_client_publish(esp_mqtt_client_handle_t client, const char *topic, const char *data, int size, int qos, int retain);
