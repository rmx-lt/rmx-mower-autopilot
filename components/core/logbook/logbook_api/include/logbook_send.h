#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t logbook_send_init(void);

bool logbook_send_waiting(void);

/* The oldest lines as one message of at most 2048 bytes. The caller frees it. NULL: none, or no memory. One task calls it. */
char *logbook_send_read(uint32_t *last);

/* The server has the message with this last line. */
void logbook_send_remove(uint32_t last);

#ifdef __cplusplus
}
#endif
