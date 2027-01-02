#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before control_start_init. */
esp_err_t control_init(void);

#ifdef __cplusplus
}
#endif
