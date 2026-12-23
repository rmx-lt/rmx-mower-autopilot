#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t gateway_link_start_init(unsigned priority, uint32_t stack_size);

#ifdef __cplusplus
}
#endif
