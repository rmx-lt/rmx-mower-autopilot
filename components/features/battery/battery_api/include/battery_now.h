#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t battery_now_init(void);

/* Measures in the calling task, less than 5 ms. */
esp_err_t battery_now_read(float *volts);

#ifdef __cplusplus
}
#endif
