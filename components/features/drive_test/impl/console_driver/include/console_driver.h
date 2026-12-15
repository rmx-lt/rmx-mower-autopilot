#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t console_driver_open(void);

/* True when a whole line arrived, without its line end. Does not wait. */
bool console_driver_read(char *line, size_t size);

#ifdef __cplusplus
}
#endif
