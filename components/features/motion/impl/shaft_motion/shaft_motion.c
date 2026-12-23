#include <math.h>
#include "shaft_motion.h"

#define TURN 4096
#define MAX_SPEED 150.0f /* turns per second */
#define SMOOTH_S 0.015f

void shaft_motion_reset(shaft_motion_t *shaft) { *shaft = (shaft_motion_t){0}; }

void shaft_motion_update(shaft_motion_t *shaft, uint16_t angle, int64_t time_us)
{
    if (!shaft->started) {
        shaft->started = true;
        shaft->angle = angle;
        shaft->time_us = time_us;
        return;
    }
    const float dt = (time_us - shaft->time_us) * 1e-6f;
    if (dt <= 0) return;
    float moved = ((angle - shaft->angle + TURN + TURN / 2) & (TURN - 1)) - TURN / 2;
    /* After a long gap, more than half a turn is possible: take the whole turns from the last speed. With short gaps
     * the angle alone is certain, so a wrong speed corrects itself. */
    if (dt * MAX_SPEED > 0.5f) moved += TURN * roundf((shaft->speed * dt * TURN - moved) / TURN);
    shaft->turns += moved / TURN;
    shaft->speed += (moved / TURN / dt - shaft->speed) * dt / (dt + SMOOTH_S);
    shaft->angle = angle;
    shaft->time_us = time_us;
}
