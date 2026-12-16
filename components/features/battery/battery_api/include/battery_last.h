#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { BATTERY_OK, BATTERY_WARNING, BATTERY_CRITICAL } battery_state_t;

typedef struct {
    float volts;
    float level; /* %, at rest */
    battery_state_t state;
} battery_status_t;

esp_err_t battery_last_init(void);

/* All zero before the first battery_update. */
void battery_last_read(battery_status_t *out);

#ifdef __cplusplus
}
#endif
