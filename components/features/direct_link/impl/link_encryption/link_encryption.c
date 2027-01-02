#include <stdlib.h>
#include <string.h>
#include "certificate_text.h"
#include "connection_memory_part.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_tls.h"
#include "link_encryption.h"
#include "lwip/sockets.h"

static const char *TAG = "encryption";

static int receive(httpd_handle_t server, int socket, char *out, size_t size, int flags)
{
    const ssize_t count = esp_tls_conn_read(httpd_sess_get_transport_ctx(server, socket), out, size);
    return count < 0 ? HTTPD_SOCK_ERR_FAIL : count;
}

static int send_all(httpd_handle_t server, int socket, const char *data, size_t size, int flags)
{
    const ssize_t count = esp_tls_conn_write(httpd_sess_get_transport_ctx(server, socket), data, size);
    return count < 0 ? HTTPD_SOCK_ERR_FAIL : count;
}

static int count_waiting(httpd_handle_t server, int socket)
{
    return esp_tls_get_bytes_avail(httpd_sess_get_transport_ctx(server, socket));
}

static void end(void *tls) { esp_tls_server_session_delete(tls); }

static esp_err_t shake_hands(esp_tls_t *tls, int socket, int64_t end_us)
{
    for (;;) {
        const int result = esp_tls_server_session_continue_async(tls);
        if (result == 0) return ESP_OK;
        if (result != ESP_TLS_ERR_SSL_WANT_READ && result != ESP_TLS_ERR_SSL_WANT_WRITE) return ESP_FAIL;
        const int64_t left = end_us - esp_timer_get_time();
        if (left <= 0) return ESP_ERR_TIMEOUT;
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(socket, &ready);
        struct timeval wait = {.tv_sec = left / 1000000, .tv_usec = left % 1000000};
        const bool reads = result == ESP_TLS_ERR_SSL_WANT_READ;
        if (select(socket + 1, reads ? &ready : NULL, reads ? NULL : &ready, NULL, &wait) < 0) return ESP_FAIL;
    }
}

static esp_err_t open_connection(httpd_handle_t server, int socket, int wait_ms)
{
    const int64_t start = esp_timer_get_time();
    esp_err_t err = certificate_init();
    if (err != ESP_OK) return err;
    char *text = certificate_text_read();
    if (!text) {
        ESP_LOGW(TAG, "a connection is refused: no certificate is stored");
        return ESP_ERR_NOT_FOUND;
    }
    esp_tls_cfg_server_t config = {
        .servercert_buf = (const unsigned char *)text,
        .servercert_bytes = strlen(text) + 1,
        .serverkey_buf = (const unsigned char *)text,
        .serverkey_bytes = strlen(text) + 1,
    };
    esp_tls_t *tls = esp_tls_init();
    err = tls ? esp_tls_server_session_init(&config, socket, tls) : ESP_ERR_NO_MEM;
    for (volatile char *c = text; *c; c++) *c = 0;
    free(text);
    const int flags = fcntl(socket, F_GETFL, 0);
    if (err == ESP_OK && fcntl(socket, F_SETFL, flags | O_NONBLOCK) != 0) err = ESP_FAIL;
    if (err == ESP_OK) err = shake_hands(tls, socket, start + wait_ms * 1000LL);
    if (err == ESP_OK && fcntl(socket, F_SETFL, flags) != 0) err = ESP_FAIL;
    const int took_ms = (esp_timer_get_time() - start) / 1000;
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "a connection failed after %d ms: %s", took_ms, esp_err_to_name(err));
        if (tls) esp_tls_server_session_delete(tls);
        return err;
    }
    httpd_sess_set_transport_ctx(server, socket, tls, end);
    httpd_sess_set_recv_override(server, socket, receive);
    httpd_sess_set_send_override(server, socket, send_all);
    httpd_sess_set_pending_override(server, socket, count_waiting);
    ESP_LOGI(TAG, "connection open after %d ms", took_ms);
    return ESP_OK;
}

esp_err_t link_encryption_start(httpd_handle_t server, int socket, int wait_ms)
{
    esp_err_t err = connection_memory_init();
    if (err != ESP_OK) return err;
    if (!connection_memory_part_take(CONNECTION_MEMORY_LINK)) {
        ESP_LOGW(TAG, "a connection is refused: not enough memory");
        return ESP_ERR_NO_MEM;
    }
    err = open_connection(server, socket, wait_ms);
    connection_memory_part_release(CONNECTION_MEMORY_LINK);
    return err;
}
