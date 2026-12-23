#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Connects to the NTRIP server when its login, the internet and a position are there, and gives the corrections to the GNSS module. */
esp_err_t corrections_start_init(unsigned priority, uint32_t stack_size);

#ifdef __cplusplus
}
#endif
