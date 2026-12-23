#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Gets the certificates from the server after a person approved the code of the mower. */
esp_err_t enrollment_start_init(unsigned priority, uint32_t stack_size);

#ifdef __cplusplus
}
#endif
