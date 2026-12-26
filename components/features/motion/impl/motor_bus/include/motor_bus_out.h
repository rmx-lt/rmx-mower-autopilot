#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "motor_bus_chip.h"

#ifdef __cplusplus
extern "C" {
#endif

/* data starts with the register number. Not for the hub */
esp_err_t motor_bus_out_write(motor_bus_chip_t chip, const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
