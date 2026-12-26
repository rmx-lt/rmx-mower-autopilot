#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint16_t angle; /* 4096 for one turn */
    int64_t time_us;
} shaft_motion_reading_t;

typedef struct {
    bool started;
    uint16_t angle;
    int64_t time_us;
    double turns;
    float speed; /* turns per second */
} shaft_motion_t;

void shaft_motion_reset(shaft_motion_t *shaft);

/* The two readings must be less than 3.33 ms apart, or the pair changes nothing and the result is false. */
bool shaft_motion_update(shaft_motion_t *shaft, const shaft_motion_reading_t pair[2]);

#ifdef __cplusplus
}
#endif
