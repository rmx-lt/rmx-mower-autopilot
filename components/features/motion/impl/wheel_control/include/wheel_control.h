#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct { float wheel_diameter, track_width, wheel_ratio; } wheel_control_size_t;

typedef struct { float full_speed, deadband, kp, ki; } wheel_control_gains_t;

/* Motor shaft turns per second for a forward speed in m/s and a turn rate in rad/s, positive to the left. */
void wheel_control_mix(const wheel_control_size_t *size, float forward, float turn, float *left, float *right);

/* Duty in % that holds target. integral is the state of the wheel: set it to 0 before the first call. */
float wheel_control_step(const wheel_control_gains_t *gains, float *integral, float target, float speed, float dt);

#ifdef __cplusplus
}
#endif
