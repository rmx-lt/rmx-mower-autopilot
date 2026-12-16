#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t access_point_driver_open(const char *name, const char *password);

#ifdef __cplusplus
}
#endif
