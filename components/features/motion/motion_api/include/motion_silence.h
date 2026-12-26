#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before motion_start_init. */
esp_err_t motion_silence_init(void);

/* For a test: from now on, the I2C bus does not answer for this time. At most 2 s */
esp_err_t motion_silence_start(float seconds);

#ifdef __cplusplus
}
#endif
