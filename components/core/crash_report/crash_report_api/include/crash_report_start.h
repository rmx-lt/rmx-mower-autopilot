#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Reads the report of the last crash and checks it. A damaged one is deleted, and that takes up to some seconds: the motors must not run. */
esp_err_t crash_report_start_init(void);

#ifdef __cplusplus
}
#endif
