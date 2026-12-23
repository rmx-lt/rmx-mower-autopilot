#pragma once
#include <stdbool.h>
#include "esp_err.h"
#define HTTP_GET 1
#define HTTP_POST 3
#define HTTPD_500_INTERNAL_SERVER_ERROR 500
#define ESP_HTTPD_DEF_CTRL_PORT 32768
#define HTTPD_RESP_USE_STRLEN -1
#include <sys/types.h>
#define HTTPD_403_FORBIDDEN 403
typedef void *httpd_handle_t;
typedef struct { int fd; } httpd_req_t;
typedef enum { HTTPD_WS_TYPE_TEXT = 1, HTTPD_WS_TYPE_CLOSE = 8, HTTPD_WS_TYPE_PING = 9, HTTPD_WS_TYPE_PONG = 10 } httpd_ws_type_t;
typedef struct { bool final; httpd_ws_type_t type; uint8_t *payload; size_t len; } httpd_ws_frame_t;
typedef struct {
    struct ifreq *if_name;
    unsigned task_priority; size_t stack_size; bool lru_purge_enable;
    unsigned server_port, ctrl_port, max_open_sockets;
    int recv_wait_timeout, send_wait_timeout;
    bool keep_alive_enable;
    int keep_alive_idle, keep_alive_interval, keep_alive_count;
    esp_err_t (*open_fn)(httpd_handle_t server, int fd);
    void (*close_fn)(httpd_handle_t server, int fd);
} httpd_config_t;
#define HTTPD_DEFAULT_CONFIG() {.ctrl_port = ESP_HTTPD_DEF_CTRL_PORT}
typedef struct {
    const char *uri; int method;
    esp_err_t (*handler)(httpd_req_t *);
    bool is_websocket;
    esp_err_t (*ws_pre_handshake_cb)(httpd_req_t *);
    esp_err_t (*ws_post_handshake_cb)(httpd_req_t *);
} httpd_uri_t;
esp_err_t httpd_start(httpd_handle_t *out, const httpd_config_t *config);
esp_err_t httpd_register_uri_handler(httpd_handle_t server, const httpd_uri_t *uri);
esp_err_t httpd_queue_work(httpd_handle_t server, void (*work)(void *), void *arg);
esp_err_t httpd_sess_trigger_close(httpd_handle_t server, int fd);
#define HTTPD_SOCK_ERR_FAIL -1
typedef int (*httpd_recv_func_t)(httpd_handle_t server, int fd, char *out, size_t size, int flags);
typedef int (*httpd_send_func_t)(httpd_handle_t server, int fd, const char *data, size_t size, int flags);
typedef int (*httpd_pending_func_t)(httpd_handle_t server, int fd);
void *httpd_sess_get_transport_ctx(httpd_handle_t server, int fd);
void httpd_sess_set_transport_ctx(httpd_handle_t server, int fd, void *context, void (*end)(void *));
esp_err_t httpd_sess_set_recv_override(httpd_handle_t server, int fd, httpd_recv_func_t run);
esp_err_t httpd_sess_set_send_override(httpd_handle_t server, int fd, httpd_send_func_t run);
esp_err_t httpd_sess_set_pending_override(httpd_handle_t server, int fd, httpd_pending_func_t run);
int httpd_req_to_sockfd(httpd_req_t *request);
size_t httpd_req_get_hdr_value_len(httpd_req_t *request, const char *name);
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *request, const char *name, char *out, size_t size);
esp_err_t httpd_resp_set_hdr(httpd_req_t *request, const char *name, const char *value);
esp_err_t httpd_resp_send(httpd_req_t *request, const char *text, ssize_t size);
esp_err_t httpd_resp_send_err(httpd_req_t *request, int error, const char *text);
esp_err_t httpd_ws_recv_frame(httpd_req_t *request, httpd_ws_frame_t *frame, size_t size);
esp_err_t httpd_ws_send_frame_async(httpd_handle_t server, int fd, httpd_ws_frame_t *frame);
