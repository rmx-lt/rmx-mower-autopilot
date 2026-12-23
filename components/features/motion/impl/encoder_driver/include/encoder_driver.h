#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t encoder_driver_open(void);

/* shaft: 0 left, 1 right, 2 blade. angle: 0 to 4095 for one turn, growing when the shaft turns forward. */
esp_err_t encoder_driver_read(unsigned shaft, uint16_t *angle);

#ifdef __cplusplus
}
#endif
