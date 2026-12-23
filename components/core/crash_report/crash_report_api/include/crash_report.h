#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before crash_report_start_init. */
esp_err_t crash_report_init(void);

/* The mower holds a report. */
bool crash_report_exists(void);

#ifdef __cplusplus
}
#endif
