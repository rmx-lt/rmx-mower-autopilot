#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOTOR_OUTPUT_COUNT 3

esp_err_t motor_output_driver_open(void);

/* Duty in % for left, right and blade. The outputs go off by themselves 100 ms after the last write. */
esp_err_t motor_output_driver_write(const float duty[MOTOR_OUTPUT_COUNT]);

#ifdef __cplusplus
}
#endif
