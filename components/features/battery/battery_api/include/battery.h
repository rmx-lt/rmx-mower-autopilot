#pragma once

#include <stdbool.h>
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

esp_err_t battery_init(void);

/* Call it about 10 times per second, from one task. It saves the level to flash only while motors_on is false. */
esp_err_t battery_update(bool motors_on, battery_status_t *out);

#ifdef __cplusplus
}
#endif
