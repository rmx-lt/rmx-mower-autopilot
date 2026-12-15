#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool started;
    uint16_t angle;
    int64_t time_us;
    double turns;
    float speed; /* turns per second */
} shaft_motion_t;

void shaft_motion_reset(shaft_motion_t *shaft);

void shaft_motion_update(shaft_motion_t *shaft, uint16_t angle, int64_t time_us);

#ifdef __cplusplus
}
#endif
