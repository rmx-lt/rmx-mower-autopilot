#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "access_point_driver.h"
#include "cJSON.h"
#include "control.h"
#include "control_connection.h"
#include "control_receive.h"
#include "direct_link.h"
#include "esp_heap_caps.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "link_encryption.h"
#include "logbook_secret.h"
#include "lwip/sockets.h"
#include "name_server.h"
#include "page_server.h"
#include "storage_password.h"

#define APP_PAGE "https://app.rmx.lt"
#define PORT 443
#define MAX_SOCKETS 3 /* each one takes about 35 KB: the client, the next one, and one that says nothing */
#define MAX_MESSAGE 4096
#define QUEUED 32
#define QUEUED_SAMPLES 16 /* one message of each stream */
#define QUEUED_TELEMETRY 8 /* a slow link loses telemetry first, acks only when all places are taken */
#define PING_US 1000000
#define SILENCE_US 5000000
#define SOCKET_WAIT_S 1
#define OPEN_WAIT_MS 3000
#define OPEN_WAIT_BUSY_MS 200 /* the setpoints of the open link wait meanwhile, and after 400 ms the motors stop */
#define PRESENT_US 1500000 /* a client answers each ping */
#define SIGNAL_US 9000000 /* control asks every 10 s */
#define ASK_AGAIN_US 1000000 /* the server has room for 6 requests, and a close must always fit */

_Static_assert(sizeof((struct ifreq *)0)->ifr_name == ACCESS_POINT_INTERFACE_SIZE, "the name fits");

static const char *TAG = "link";
static httpd_handle_t s_server;
static QueueHandle_t s_queue; /* texts for the client, each one allocated */
static atomic_bool s_asked;
static atomic_int s_signal; /* of the client, in dBm. 0: not known */
static atomic_uint s_address; /* of the client, IPv4 */

/* Only the server task uses these. */
static int s_client = -1;
static int64_t s_heard_us, s_ping_us;
static char *s_frame; /* of MAX_MESSAGE + 1 bytes, and kept. Not fixed data: see main/start_memory.ld */

static void empty_queue(void)
{
    char *text;
    while (xQueueReceive(s_queue, &text, 0) == pdTRUE) free(text);
}

static esp_err_t write_frame(httpd_ws_type_t type, char *text)
{
    httpd_ws_frame_t frame = {.type = type, .payload = (uint8_t *)text, .len = text ? strlen(text) : 0};
    return httpd_ws_send_frame_async(s_server, s_client, &frame);
}

/* Without it, TCP keeps what a lost client did not confirm, about 25 KB, and repeats it for many minutes after the close. */
static void abort_at_close(int fd)
{
    if (setsockopt(fd, SOL_SOCKET, SO_LINGER, &(struct linger){.l_onoff = 1}, sizeof(struct linger)) != 0) ESP_LOGE(TAG, "the socket keeps its memory");
}

static void drop_client(const char *why)
{
    if (s_client < 0) return;
    ESP_LOGI(TAG, "link closed: %s", why);
    const int fd = s_client;
    s_client = -1;
    control_close(CONTROL_LINK);
    empty_queue();
    abort_at_close(fd);
    if (httpd_sess_trigger_close(s_server, fd) != ESP_OK) ESP_LOGE(TAG, "the socket stays open");
}

/* Runs in the server task, at least with each telemetry message. */
static void serve_client(void *arg)
{
    atomic_store(&s_asked, false);
    if (s_client < 0) {
        empty_queue();
        return;
    }
    const int64_t now = esp_timer_get_time();
    if (now - s_heard_us > SILENCE_US) {
        drop_client("nothing heard for 5 s");
        return;
    }
    esp_err_t err = ESP_OK;
    if (now - s_ping_us >= PING_US) {
        s_ping_us = now;
        err = write_frame(HTTPD_WS_TYPE_PING, NULL);
    }
    char *text;
    while (err == ESP_OK && xQueueReceive(s_queue, &text, 0) == pdTRUE) {
        err = write_frame(HTTPD_WS_TYPE_TEXT, text);
        free(text);
    }
    if (err != ESP_OK) drop_client("cannot send");
}

static void queue_message(const char *type, const char *json)
{
    if (strcmp(type, "telemetry") == 0 && uxQueueMessagesWaiting(s_queue) >= QUEUED_TELEMETRY) return;
    if (strcmp(type, "monitor") == 0 && uxQueueMessagesWaiting(s_queue) >= QUEUED_SAMPLES) return;
    const size_t size = strlen(type) + strlen(json) + sizeof "{\"type\":\"\",\"data\":}";
    char *text = malloc(size);
    if (!text) return;
    snprintf(text, size, "{\"type\":\"%s\",\"data\":%s}", type, json);
    if (xQueueSend(s_queue, &text, 0) != pdTRUE) free(text);
}

static void ask_server(void)
{
    static int64_t asked_us;
    const int64_t now = esp_timer_get_time();
    if (!uxQueueMessagesWaiting(s_queue) || (atomic_load(&s_asked) && now - asked_us < ASK_AGAIN_US)) return;
    asked_us = now;
    atomic_store(&s_asked, true);
    httpd_queue_work(s_server, serve_client, NULL);
}

/* A client that comes back by itself must know that another one took its place, or the two close each other for ever.
 * It answers with its own close, and then the server closes the socket. */
static void replace_client(void)
{
    if (s_client < 0) return;
    static const uint8_t reason[] = {4001 >> 8, 4001 & 0xFF, 'r', 'e', 'p', 'l', 'a', 'c', 'e', 'd'};
    httpd_ws_frame_t frame = {.final = true, .type = HTTPD_WS_TYPE_CLOSE, .payload = (uint8_t *)reason, .len = sizeof reason};
    if (httpd_ws_send_frame_async(s_server, s_client, &frame) != ESP_OK) {
        drop_client("a new client came");
        return;
    }
    ESP_LOGI(TAG, "link closed: a new client came");
    abort_at_close(s_client); /* it is often the same client, which lost the Wi-Fi and never answers */
    s_client = -1;
    control_close(CONTROL_LINK);
    empty_queue();
}

/* Keeps the web pages of other addresses away. A program that is not a browser sends no Origin. */
static esp_err_t check_origin(httpd_req_t *request)
{
    char origin[sizeof APP_PAGE];
    if (httpd_req_get_hdr_value_len(request, "Origin") == 0) return ESP_OK;
    if (httpd_req_get_hdr_value_str(request, "Origin", origin, sizeof origin) == ESP_OK && strcmp(origin, APP_PAGE) == 0) return ESP_OK;
    httpd_resp_send_err(request, HTTPD_403_FORBIDDEN, NULL);
    return ESP_FAIL;
}

/* The server listens for IPv6, so an IPv4 address is in the last 4 bytes. */
static uint32_t read_address(int fd)
{
    struct sockaddr_in6 from = {0};
    socklen_t size = sizeof from;
    if (getpeername(fd, (struct sockaddr *)&from, &size) != 0) return 0;
    if (from.sin6_family == AF_INET) return ((struct sockaddr_in *)&from)->sin_addr.s_addr;
    uint32_t address;
    memcpy(&address, (const uint8_t *)&from.sin6_addr + 12, sizeof address);
    return address;
}

static esp_err_t take_client(httpd_req_t *request)
{
    replace_client();
    s_client = httpd_req_to_sockfd(request);
    /* Without it, TCP holds a small message back until the client confirms the one before, up to 0.2 s. */
    setsockopt(s_client, IPPROTO_TCP, TCP_NODELAY, &(int){1}, sizeof(int));
    s_address = read_address(s_client);
    s_heard_us = esp_timer_get_time();
    s_ping_us = s_heard_us;
    ESP_LOGI(TAG, "link open");
    control_open(CONTROL_LINK, queue_message, ask_server);
    return ESP_OK;
}

static void read_message(const char *text)
{
    cJSON *root = cJSON_Parse(text);
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "type"));
    char *data = type ? cJSON_PrintUnformatted(cJSON_GetObjectItemCaseSensitive(root, "data")) : NULL;
    if (data) control_receive_message(CONTROL_LINK, type, data);
    free(data);
    cJSON_Delete(root);
}

static esp_err_t receive(httpd_req_t *request)
{
    httpd_ws_frame_t frame = {0};
    esp_err_t err = httpd_ws_recv_frame(request, &frame, 0);
    if (err != ESP_OK || frame.len > MAX_MESSAGE) return ESP_FAIL; /* closes the link */
    frame.payload = (uint8_t *)s_frame;
    if (frame.len) err = httpd_ws_recv_frame(request, &frame, frame.len);
    if (err != ESP_OK) return err;
    if (httpd_req_to_sockfd(request) != s_client) return ESP_OK; /* an older client that is about to close */
    s_heard_us = esp_timer_get_time();
    s_frame[frame.len] = 0;
    if (frame.type == HTTPD_WS_TYPE_TEXT && frame.final) read_message(s_frame);
    return ESP_OK;
}

static esp_err_t open_socket(httpd_handle_t server, int fd)
{
    const bool busy = s_client >= 0 && esp_timer_get_time() - s_heard_us < PRESENT_US;
    const esp_err_t err = link_encryption_start(server, fd, busy ? OPEN_WAIT_BUSY_MS : OPEN_WAIT_MS);
    if (err == ESP_ERR_TIMEOUT) abort_at_close(fd);
    return err;
}

static void close_socket(httpd_handle_t server, int fd)
{
    if (fd == s_client) {
        s_client = -1;
        ESP_LOGI(TAG, "link closed by the client");
        control_close(CONTROL_LINK);
        empty_queue();
    }
    close(fd);
}

static void read_signal(void *arg) { s_signal = access_point_driver_ioctl_signal(s_address); }

static void tell_condition(control_connection_t *out)
{
    static int64_t asked_us;
    const int clients = access_point_driver_ioctl_clients();
    const int64_t now = esp_timer_get_time();
    if (clients <= 0) {
        s_signal = 0;
    } else if (now - asked_us >= SIGNAL_US) {
        asked_us = now;
        page_server_run(read_signal); /* it waits for the Wi-Fi chip, and the motors wait for this function */
    }
    *out = (control_connection_t){.up = clients >= 0, .clients = clients > 0 ? clients : 0, .signal_dbm = s_signal};
}

esp_err_t direct_link_init(unsigned priority, uint32_t stack_size)
{
    if (s_server) return ESP_OK;
    char password[STORAGE_PASSWORD_SIZE];
    esp_err_t err = control_init();
    if (err == ESP_OK) err = control_receive_init();
    if (err == ESP_OK) err = control_connection_init();
    if (err == ESP_OK) err = storage_password_init();
    if (err == ESP_OK) err = logbook_secret_init();
    if (err != ESP_OK) return err;
    control_connection_watch(CONTROL_LINK, tell_condition);
    err = storage_password_get(password);
    if (err == ESP_ERR_NOT_FOUND) ESP_LOGW(TAG, "no Wi-Fi network: no password is stored. Type wifi <password>");
    if (err == ESP_OK) logbook_secret_set(LOGBOOK_WIFI_PASSWORD, password);
    if (err == ESP_OK) err = access_point_driver_open("mower", password);
    struct ifreq network = {0};
    if (err == ESP_OK) err = access_point_driver_ioctl_interface(network.ifr_name);
    if (err != ESP_OK) return err;

    if (!s_queue) s_queue = xQueueCreate(QUEUED, sizeof(char *));
    if (!s_frame) s_frame = heap_caps_malloc(MAX_MESSAGE + 1, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_queue || !s_frame) {
        ESP_LOGE(TAG, "the link does not start: no memory");
        return ESP_ERR_NO_MEM;
    }
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.task_priority = priority;
    config.stack_size = stack_size;
    config.server_port = PORT;
    config.if_name = &network;
    config.max_open_sockets = MAX_SOCKETS;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = SOCKET_WAIT_S;
    config.send_wait_timeout = SOCKET_WAIT_S;
    config.keep_alive_enable = true; /* ends every connection after 5 s without a sign of life, also one that is not the client */
    config.keep_alive_idle = 3;
    config.keep_alive_interval = 1;
    config.keep_alive_count = 2;
    config.open_fn = open_socket;
    config.close_fn = close_socket;
    static const httpd_uri_t link = {
        .uri = "/link",
        .method = HTTP_GET,
        .handler = receive,
        .is_websocket = true,
        .ws_pre_handshake_cb = check_origin,
        .ws_post_handshake_cb = take_client,
    };
    err = httpd_start(&s_server, &config);
    if (err == ESP_OK) err = httpd_register_uri_handler(s_server, &link);
    if (err == ESP_OK) err = name_server_start(network.ifr_name);
    if (err == ESP_OK) err = page_server_start(&network, priority - 1); /* the page must not hold up the link */
    if (err != ESP_OK) ESP_LOGE(TAG, "the link does not start: %s", esp_err_to_name(err));
    return err;
}
