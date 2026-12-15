#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t battery_sensor_driver_open(void);

esp_err_t battery_sensor_driver_read(float *pin_volts);

#ifdef __cplusplus
}
#endif
