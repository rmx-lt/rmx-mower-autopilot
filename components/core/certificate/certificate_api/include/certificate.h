#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t certificate_init(void);

/* The end of the stored certificate in Unix time, 0 if none is stored. */
uint32_t certificate_until(void);

#ifdef __cplusplus
}
#endif
