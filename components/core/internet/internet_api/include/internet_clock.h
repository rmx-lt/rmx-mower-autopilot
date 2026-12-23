#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t internet_clock_init(void);

/* Unix time in seconds. False: no time from the internet since the start of the mower. */
bool internet_clock_read(double *out);

#ifdef __cplusplus
}
#endif
