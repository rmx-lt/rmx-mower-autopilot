#pragma once

#include <stddef.h>
#include <stdint.h>
#include "gnss.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Gives one whole correction (RTCM 3) to the module. The commands for the module never land inside it. It waits until the bytes are on the
 * line, up to 90 ms. */
void gnss_correction_write(const uint8_t *data, size_t size);

#ifdef __cplusplus
}
#endif
