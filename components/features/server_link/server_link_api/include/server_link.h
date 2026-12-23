#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool online;       /* the mower is logged in, and the server is there */
    uint32_t seconds;  /* since when */
    const char *error; /* why it is offline, for people. NULL while it is online */
} server_link_status_t;

/* ESP_ERR_INVALID_STATE before server_link_start_init. */
esp_err_t server_link_init(void);

void server_link_read(server_link_status_t *out);

#ifdef __cplusplus
}
#endif
