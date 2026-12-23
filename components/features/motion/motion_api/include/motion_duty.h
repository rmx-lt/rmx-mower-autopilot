#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before motion_start_init. */
esp_err_t motion_duty_init(void);

/* % of the battery voltage, without speed control. The rules of motion_drive hold. */
void motion_duty_set(float left, float right, float blade);

#ifdef __cplusplus
}
#endif
