#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float volts;
    float level; /* %, at rest */
} battery_status_t;

esp_err_t battery_last_init(void);

/* All zero before the first battery_update. */
void battery_last_read(battery_status_t *out);

#ifdef __cplusplus
}
#endif
