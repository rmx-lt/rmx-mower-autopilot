#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float level;   /* % */
    float rest_s;
    float volts;   /* smoothed while at rest */
} battery_level_t;

void battery_level_start(battery_level_t *battery, float saved_level);

void battery_level_update(battery_level_t *battery, float volts, bool motors_on, float dt);

#ifdef __cplusplus
}
#endif
