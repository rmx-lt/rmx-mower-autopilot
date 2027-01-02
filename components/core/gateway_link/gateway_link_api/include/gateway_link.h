#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before gateway_link_start_init. */
esp_err_t gateway_link_init(void);

#ifdef __cplusplus
}
#endif
