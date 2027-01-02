#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    MOTION_CONTROL_BUS_HUB,
    MOTION_CONTROL_BUS_PWM,
    MOTION_CONTROL_BUS_LEFT,
    MOTION_CONTROL_BUS_RIGHT,
    MOTION_CONTROL_BUS_BLADE,
    MOTION_CONTROL_BUS_PARTS
} motion_control_bus_part_t;

typedef enum { MOTION_CONTROL_BUS_NO_ANSWER, MOTION_CONTROL_BUS_KEPT, MOTION_CONTROL_BUS_RESTARTED, MOTION_CONTROL_BUS_UNCLEAR } motion_control_bus_state_t;

typedef struct {
    unsigned number; /* 1: the first one since the start */
    /* The first failed message */
    motion_control_bus_part_t part;
    bool writing, sda, scl;
    esp_err_t err;
    uint32_t us;
    /* The first answer after it */
    uint8_t hub, pwm;
    motion_control_bus_state_t hub_state, pwm_state;
    int32_t answer_us[MOTION_CONTROL_BUS_PARTS]; /* after the failed message. -1: none */
    float duty[3], duty_change;                  /* just before, and the largest change in 0.2 s */
    int32_t off_us;                              /* when running motors went off. -1: they did not */
    uint32_t lasted_us;
    bool gave_up; /* or else a good round came */
} motion_control_bus_failure_t;

typedef struct {
    unsigned messages[MOTION_CONTROL_BUS_PARTS], failed[MOTION_CONTROL_BUS_PARTS];
    unsigned apart;    /* pairs of readings that were too far apart */
    unsigned failures; /* also the one that is not over yet */
    unsigned powered;  /* rounds with power on a motor */
} motion_control_bus_count_t;

/* Since the start */
void motion_control_bus_read(motion_control_bus_count_t *out);

/* The oldest failure that is over. False: there is none. Only the last four wait, so ask often. */
bool motion_control_bus_next(motion_control_bus_failure_t *out);

#ifdef __cplusplus
}
#endif
