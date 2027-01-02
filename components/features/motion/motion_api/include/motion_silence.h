#pragma once

#include "motion.h"

#ifdef __cplusplus
extern "C" {
#endif

/* For a test: from now on, the I2C bus does not answer for this time. At most 2 s */
esp_err_t motion_silence_start(float seconds);

#ifdef __cplusplus
}
#endif
