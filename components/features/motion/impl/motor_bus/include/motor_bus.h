#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Use every motor bus function from one task only. */
esp_err_t motor_bus_open(void);

esp_err_t motor_bus_read(unsigned hub_channel, uint8_t address, uint8_t reg, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif
