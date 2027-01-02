#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { MOTION_LEFT, MOTION_RIGHT, MOTION_BLADE, MOTION_SHAFTS } motion_shaft_t;

typedef enum { MOTION_OK, MOTION_MOTOR_STALL_LEFT, MOTION_MOTOR_STALL_RIGHT, MOTION_BLADE_STALL, MOTION_BUS_FAILED } motion_fault_t;

typedef struct {
    float duty[MOTION_SHAFTS];   /* % */
    float target[MOTION_SHAFTS]; /* turns per second, 0 for a shaft that runs by duty */
    float speed[MOTION_SHAFTS];  /* turns per second of the motor shaft, positive forward (blade: clockwise from above) */
    double turns[MOTION_SHAFTS];
    float top_speed;             /* m/s at which the slower wheel is at 100 % duty */
    float top_turn_rate;         /* rad/s */
    unsigned read_errors;        /* encoder reads since start that failed, or were too far apart for a speed */
    float cycle_max_ms;          /* longest time from one round to the next since the last motion_stop */
    float round_max_ms;          /* longest work in one round since the last motion_stop */
    bool bus_ready;
    motion_fault_t fault;        /* stays until motion_stop */
} motion_status_t;

/* ESP_ERR_INVALID_STATE before motion_start_init. */
esp_err_t motion_init(void);

/* Repeat a command at least every 0.5 s, or the motors stop. A command is ignored while a fault is set. */
void motion_drive(float forward_m_s, float turn_rad_s, float blade_rpm);

void motion_stop(void);

void motion_read(motion_status_t *out);

#ifdef __cplusplus
}
#endif
