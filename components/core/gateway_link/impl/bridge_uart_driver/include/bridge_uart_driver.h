#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t bridge_uart_driver_open(void);

/* Waits for the first byte only. */
size_t bridge_uart_driver_read(uint8_t *out, size_t size, uint32_t timeout_ms);

/* Returns when all but the last 128 bytes are on the wire, so that a pause of the gateway board stops the bytes soon. */
void bridge_uart_driver_write(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
