#include "page_server.h"
#include <stdlib.h>
#include "enrollment_page.h"
#include "esp_http_server.h"

#define PORT 80
#define STACK 6144
#define MAX_SOCKETS 3

static httpd_handle_t s_server;

static esp_err_t send_page(httpd_req_t *request)
{
    char *page = enrollment_page_open();
    if (!page) return httpd_resp_send_err(request, HTTPD_500_INTERNAL_SERVER_ERROR, NULL);
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    const esp_err_t err = httpd_resp_send(request, page, HTTPD_RESP_USE_STRLEN);
    free(page);
    return err;
}

esp_err_t page_server_start(struct ifreq *network, unsigned priority)
{
    if (s_server) return ESP_OK;
    esp_err_t err = enrollment_page_init();
    if (err != ESP_OK) return err;
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.task_priority = priority;
    config.stack_size = STACK;
    config.server_port = PORT;
    config.ctrl_port = ESP_HTTPD_DEF_CTRL_PORT + 1; /* the server of the link has the other one */
    config.if_name = network;
    config.max_open_sockets = MAX_SOCKETS;
    config.lru_purge_enable = true;
    config.recv_wait_timeout = 1;
    config.send_wait_timeout = 1;
    err = httpd_start(&s_server, &config);
    static const httpd_uri_t page = {.uri = "/", .method = HTTP_GET, .handler = send_page};
    return err == ESP_OK ? httpd_register_uri_handler(s_server, &page) : err;
}

void page_server_run(void (*work)(void *))
{
    if (s_server) httpd_queue_work(s_server, work, NULL);
}
