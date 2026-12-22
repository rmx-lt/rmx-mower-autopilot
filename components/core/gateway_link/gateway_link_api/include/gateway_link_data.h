#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The bytes of the modem, for one reader and one writer. */

esp_err_t gateway_link_data_init(void);

/* The bytes from the modem are kept from now on. Without a start they are dropped. */
void gateway_link_data_start(void);

void gateway_link_data_stop(void);

/* Waits for the first byte only. The reader has 350 ms before a modem at full speed fills the buffer. */
size_t gateway_link_data_read(void *out, size_t size, uint32_t timeout_ms);

/* Returns how many bytes went out: fewer than size when the gateway board asked for a pause and it lasted longer than the timeout. */
size_t gateway_link_data_write(const void *data, size_t size, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
