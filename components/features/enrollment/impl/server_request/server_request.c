#include "server_request.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "connection_memory_part.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"

#define SERVER "https://app.rmx.lt"
#define WAIT_MS 15000

static esp_err_t read_header(esp_http_client_event_t *event)
{
    if (event->event_id == HTTP_EVENT_ON_HEADER && strcasecmp(event->header_key, "Retry-After") == 0) *(int *)event->user_data = atoi(event->header_value);
    return ESP_OK;
}

/* The status, or 0 */
static int exchange(esp_http_client_handle_t client, const char *json, char *body, size_t body_size)
{
    const int size = strlen(json);
    if (esp_http_client_open(client, size) != ESP_OK || esp_http_client_write(client, json, size) != size) return 0;
    if (esp_http_client_fetch_headers(client) < 0) return 0;
    const int got = esp_http_client_read_response(client, body, body_size);
    if (got < 0 || (size_t)got >= body_size || !esp_http_client_is_complete_data_received(client)) return 0;
    body[got] = 0;
    return esp_http_client_get_status_code(client);
}

static int post(const char *path, const char *json, char *body, size_t body_size, int *retry_after_s)
{
    char url[96];
    snprintf(url, sizeof url, SERVER "%s", path);
    const esp_http_client_config_t config = {
        .url = url,
        .method = HTTP_METHOD_POST,
        .timeout_ms = WAIT_MS,
        .disable_auto_redirect = true,
        .crt_bundle_attach = esp_crt_bundle_attach, /* without a certificate for the name of the server, there is no connection */
        .event_handler = read_header,
        .user_data = retry_after_s,
        .buffer_size = 2048,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return 0;
    int status = 0;
    if (esp_http_client_set_header(client, "Content-Type", "application/json") == ESP_OK &&
        esp_http_client_set_header(client, "Origin", SERVER) == ESP_OK) {
        status = exchange(client, json, body, body_size);
    }
    esp_http_client_cleanup(client);
    return status;
}

int server_request_post(const char *path, const char *json, char *body, size_t body_size, int *retry_after_s)
{
    *retry_after_s = 0;
    if (connection_memory_init() != ESP_OK || !connection_memory_part_take(CONNECTION_MEMORY_REQUEST)) return 0;
    const int status = post(path, json, body, body_size, retry_after_s);
    connection_memory_part_release(CONNECTION_MEMORY_REQUEST);
    return status;
}

const char *server_request_address(void) { return SERVER; }
