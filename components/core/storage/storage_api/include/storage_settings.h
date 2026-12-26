#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SETTING_BUS_KHZ,           /* applies when the bus opens */
    SETTING_ROUNDS_PER_S,      /* how often the encoders are read and the motors are set */
    SETTING_BUS_SILENCE,       /* s, how long the motors run on while the I2C bus is silent */
    SETTING_BATTERY_SCALE,     /* battery volts for one volt at the sensor pin */
    SETTING_WHEEL_RATIO,       /* encoder turns for one wheel turn */
    SETTING_FULL_LEFT,         /* encoder turns per second at 100 % duty, forward */
    SETTING_FULL_RIGHT,
    SETTING_BACK_LEFT,         /* the same backward: the wheel motors are faster in one direction */
    SETTING_BACK_RIGHT,
    SETTING_FULL_BLADE,        /* for both directions */
    SETTING_DEADBAND_LEFT,     /* % duty at which the motor starts to turn */
    SETTING_DEADBAND_RIGHT,
    SETTING_DEADBAND_BLADE,
    SETTING_KP,                /* % duty for an error of 1 turn per second */
    SETTING_KI,                /* % duty per second for an error of 1 turn per second */
    SETTING_BLADE_KP,          /* the same for the blade, which speeds up more slowly */
    SETTING_BLADE_KI,
    SETTING_WHEEL_RAMP,        /* % per second */
    SETTING_BLADE_RAMP,        /* % per second */
    SETTING_STALL_DUTY,        /* % duty above which a shaft must turn */
    SETTING_STALL_TIME,        /* s */
    SETTING_LONG_RUN,          /* s */
    SETTING_BUTTON_SEQUENCE,   /* index of the sequence that the button starts */
    SETTING_LIMIT_MAX,         /* m/s, 0 for no limit. The order of the five limits is the one of wiki Mower-Protocol */
    SETTING_LIMIT_TRANSIT,
    SETTING_LIMIT_EDGE,
    SETTING_LIMIT_FILL,
    SETTING_LIMIT_MANUAL,
    SETTING_COUNT
} storage_setting_t;

esp_err_t storage_settings_init(void);

float storage_settings_get(storage_setting_t id);

#ifdef __cplusplus
}
#endif
