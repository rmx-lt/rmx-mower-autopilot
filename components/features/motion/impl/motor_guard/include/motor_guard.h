#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

float motor_guard_ramp(float now, float wanted, float max_step);

/* blocked_s is the state of the shaft: set it to 0 before the first call. */
bool motor_guard_stalled(float *blocked_s, float duty, float speed, float dt, float stall_duty, float stall_time);

#ifdef __cplusplus
}
#endif
