#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before enrollment_start_init. */
esp_err_t enrollment_init(void);

#ifdef __cplusplus
}
#endif
