#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define MOTOR_OUTPUT_COUNT 3

esp_err_t motor_output_driver_open(void);

/* Duty in % for left, right and blade. The outputs go off by themselves 100 ms after the last write or hold. */
esp_err_t motor_output_driver_write(const float duty[MOTOR_OUTPUT_COUNT]);

/* Needs no I2C. False: the outputs are off, and only a write switches them on. */
bool motor_output_driver_ioctl_hold(void);

typedef enum { MOTOR_OUTPUT_DRIVER_KEPT, MOTOR_OUTPUT_DRIVER_RESTARTED, MOTOR_OUTPUT_DRIVER_UNCLEAR } motor_output_driver_state_t;

/* If the board still has its setup. Only reads */
esp_err_t motor_output_driver_read(uint8_t *mode, motor_output_driver_state_t *state);

#ifdef __cplusplus
}
#endif
