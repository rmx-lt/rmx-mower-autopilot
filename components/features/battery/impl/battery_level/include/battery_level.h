#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float level;   /* % */
    float rest_s;
    float volts;   /* smoothed while at rest */
    float average; /* V, over about AVERAGE_S, for people */
    bool known;    /* a level was measured since the battery was connected */
} battery_level_t;

/* Starts with a battery of all zero. */
void battery_level_update(battery_level_t *battery, float volts, bool motors_on, float dt);

#ifdef __cplusplus
}
#endif
