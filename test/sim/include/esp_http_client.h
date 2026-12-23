#pragma once
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
typedef struct sim_http_client *esp_http_client_handle_t;
typedef enum { HTTP_EVENT_ON_CONNECTED = 1, HTTP_EVENT_ON_HEADER } esp_http_client_event_id_t;
typedef struct {
    esp_http_client_event_id_t event_id;
    void *user_data;
    char *header_key, *header_value;
} esp_http_client_event_t;
#define HTTP_METHOD_POST 1
typedef struct {
    const char *url;
    int method, timeout_ms, buffer_size;
    bool disable_auto_redirect;
    esp_err_t (*crt_bundle_attach)(void *config);
    esp_err_t (*event_handler)(esp_http_client_event_t *event);
    void *user_data;
} esp_http_client_config_t;
esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config);
esp_err_t esp_http_client_set_header(esp_http_client_handle_t client, const char *key, const char *value);
esp_err_t esp_http_client_open(esp_http_client_handle_t client, int size);
int esp_http_client_write(esp_http_client_handle_t client, const char *data, int size);
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client);
int esp_http_client_read_response(esp_http_client_handle_t client, char *out, int size);
bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client);
int esp_http_client_get_status_code(esp_http_client_handle_t client);
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client);
