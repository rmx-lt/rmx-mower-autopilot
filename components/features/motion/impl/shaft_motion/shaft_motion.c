#include <math.h>
#include "shaft_motion.h"

#define TURN 4096
#define MAX_SPEED 150.0f /* turns per second */

void shaft_motion_reset(shaft_motion_t *shaft) { *shaft = (shaft_motion_t){0}; }

/* The shorter way from one angle to the other, in turns */
static float way(int from, int to) { return (((to - from + TURN + TURN / 2) & (TURN - 1)) - TURN / 2) / (float)TURN; }

bool shaft_motion_update(shaft_motion_t *shaft, const shaft_motion_reading_t pair[2])
{
    const float between = (pair[1].time_us - pair[0].time_us) * 1e-6f;
    if (between <= 0 || between * MAX_SPEED > 0.5f) return false; /* more than half a turn is possible: the way is not certain */
    const float speed = way(pair[0].angle, pair[1].angle) / between;
    if (shaft->started) {
        const float moved = way(shaft->angle, pair[1].angle);
        const float expected = (shaft->speed + speed) / 2 * (pair[1].time_us - shaft->time_us) * 1e-6f;
        shaft->turns += moved + roundf(expected - moved);
    }
    shaft->started = true;
    shaft->angle = pair[1].angle;
    shaft->time_us = pair[1].time_us;
    shaft->speed = speed;
    return true;
}
