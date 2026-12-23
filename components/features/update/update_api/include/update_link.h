#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sends a request on fw/req of wiki Mower-Protocol. It must return at once. False if it is not sent. */
typedef bool (*update_link_send_t)(const char *json);

esp_err_t update_link_init(void);

/* The server took the login, and an answer can come. This confirms a new version, so never call it earlier. */
void update_link_open(update_link_send_t send);

void update_link_close(void);

/* A message of fw/chunk. */
void update_link_receive_chunk(const void *message, size_t size);

/* A message of fw/res. */
void update_link_receive_error(const char *json);

#ifdef __cplusplus
}
#endif
