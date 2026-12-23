#include <math.h>
#include "motor_guard.h"

#define STILL 0.5f /* turns per second */

float motor_guard_ramp(float now, float wanted, float max_step)
{
    return now + fminf(fmaxf(wanted - now, -max_step), max_step);
}

bool motor_guard_stalled(float *blocked_s, float duty, float speed, float dt, float stall_duty, float stall_time)
{
    const bool blocked = fabsf(duty) >= stall_duty && fabsf(speed) < STILL;
    *blocked_s = blocked ? *blocked_s + dt : 0;
    return *blocked_s >= stall_time;
}
