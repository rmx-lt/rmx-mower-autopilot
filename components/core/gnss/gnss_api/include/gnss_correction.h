#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t gnss_correction_init(void);

/* Gives one whole correction (RTCM 3) to the module. The commands for the module never land inside it. It waits until the bytes are on the
 * line, up to 90 ms. */
void gnss_correction_write(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
