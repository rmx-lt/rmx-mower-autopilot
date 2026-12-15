#pragma once
#include <stdbool.h>
#include "esp_err.h"
#define UART_NUM_0 0
bool uart_is_driver_installed(int port);
esp_err_t uart_driver_install(int port, int rx, int tx, int queue, void *handle, int flags);
int uart_read_bytes(int port, void *out, uint32_t size, uint32_t ticks);
