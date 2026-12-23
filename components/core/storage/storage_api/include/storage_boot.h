#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t storage_boot_init(void);

uint32_t storage_boot_count(void);

#ifdef __cplusplus
}
#endif
