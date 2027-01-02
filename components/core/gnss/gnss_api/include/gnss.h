#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before gnss_start_init. */
esp_err_t gnss_init(void);

#ifdef __cplusplus
}
#endif
