#include <math.h>
#include "wheel_control.h"

#define PI_F 3.14159265f

void wheel_control_mix(const wheel_control_size_t *size, float forward, float turn, float *left, float *right)
{
    const float turns_per_m = size->wheel_ratio / (PI_F * size->wheel_diameter);
    const float side = turn * size->track_width / 2;
    *left = (forward - side) * turns_per_m;
    *right = (forward + side) * turns_per_m;
}

float wheel_control_step(const wheel_control_gains_t *gains, float *integral, float target, float speed, float dt)
{
    if (target == 0) {
        *integral = 0;
        return 0;
    }
    /* Work in the direction of the target, so that one set of limits fits both. */
    const float sign = target > 0 ? 1 : -1;
    const float wanted = target * sign;
    const float error = wanted - speed * sign;
    const float base = gains->deadband + (100 - gains->deadband) * wanted / gains->full_speed;
    const float duty = base + gains->kp * error + *integral * sign;
    const int full = duty >= 100 && error > 0, none = duty <= 0 && error < 0;
    if (!full && !none) *integral += gains->ki * error * dt * sign;
    return sign * fminf(fmaxf(duty, 0), 100);
}
