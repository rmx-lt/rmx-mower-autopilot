#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* data starts with the register number. */
esp_err_t motor_bus_out_write(unsigned hub_channel, uint8_t address, const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
