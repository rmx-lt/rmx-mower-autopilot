#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

#ifdef __cplusplus
extern "C" {
#endif

/* For open_fn of the web server. The server task stands still meanwhile, so a client that is too slow fails after wait_ms. */
esp_err_t link_encryption_start(httpd_handle_t server, int socket, int wait_ms);

#ifdef __cplusplus
}
#endif
