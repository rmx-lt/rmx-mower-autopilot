#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t button_driver_open(void);

bool button_driver_read(void);

#ifdef __cplusplus
}
#endif
