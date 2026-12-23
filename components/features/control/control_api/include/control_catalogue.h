#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before control_start_init. */
esp_err_t control_catalogue_init(void);

/* The name of part n of the list of all measurements, or NULL after the last one. */
const char *control_catalogue_part(unsigned n);

/* The JSON of part n, at most 4096 bytes. The caller frees it. NULL without memory. */
char *control_catalogue_write(unsigned n);

#ifdef __cplusplus
}
#endif
