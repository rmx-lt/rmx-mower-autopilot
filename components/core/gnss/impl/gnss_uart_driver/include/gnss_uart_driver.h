#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t gnss_uart_driver_open(void);

/* Waits for the first byte only. */
size_t gnss_uart_driver_read(char *out, size_t size, uint32_t timeout_ms);

/* Several tasks can write. The bytes of one call stay together: the UART driver has a lock for the whole call. */
void gnss_uart_driver_write(const char *data, size_t size);

#ifdef __cplusplus
}
#endif
