#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before crash_report_start_init. */
esp_err_t crash_report_init(void);

#ifdef __cplusplus
}
#endif
