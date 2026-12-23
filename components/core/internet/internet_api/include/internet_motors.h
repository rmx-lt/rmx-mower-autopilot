#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t internet_motors_init(void);

/* While a motor runs, the repair neither switches the modem off nor its radio on: both disturb the I2C bus of the motors. */
void internet_motors_set(bool running);

#ifdef __cplusplus
}
#endif
