#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t battery_sensor_driver_open(void);

/* The average of so many samples. One task at a time */
esp_err_t battery_sensor_driver_read(int samples, float *pin_volts);

#ifdef __cplusplus
}
#endif
