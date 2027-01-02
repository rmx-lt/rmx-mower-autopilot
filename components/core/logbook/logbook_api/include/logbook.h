#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before logbook_start_init. */
esp_err_t logbook_init(void);

#ifdef __cplusplus
}
#endif
