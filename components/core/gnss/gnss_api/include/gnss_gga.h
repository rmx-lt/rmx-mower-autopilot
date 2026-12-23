#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GNSS_GGA_SIZE 128

esp_err_t gnss_gga_init(void);

/* The newest GGA sentence of the module that has a position, with CR LF. False: none since the start. It holds the place of the mower:
 * never print it. */
bool gnss_gga_read(char out[GNSS_GGA_SIZE]);

#ifdef __cplusplus
}
#endif
