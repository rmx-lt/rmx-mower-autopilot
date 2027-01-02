#pragma once

#include "battery_last.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Measures in the calling task, less than 5 ms. */
esp_err_t battery_now_read(float *volts);

#ifdef __cplusplus
}
#endif
