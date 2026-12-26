#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "motor_bus_chip.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned messages[MOTOR_BUS_CHIPS], failed[MOTOR_BUS_CHIPS]; /* since the start */
    /* The last failed message */
    motor_bus_chip_t chip;
    bool writing;
    esp_err_t err;
    uint32_t us;
    bool sda, scl; /* right after it */
    bool certain;  /* it cannot have changed an output register of the PWM board */
} motor_bus_repair_t;

void motor_bus_repair_read(motor_bus_repair_t *out);

/* SDA or SCL is low between two messages. */
bool motor_bus_repair_ioctl_held(void);

/* Clock pulses can put wrong values into the PWM board: switch its outputs off before. */
esp_err_t motor_bus_repair_ioctl_renew(bool clock_pulses);

typedef enum { MOTOR_BUS_REPAIR_KEPT, MOTOR_BUS_REPAIR_RESTARTED, MOTOR_BUS_REPAIR_UNCLEAR } motor_bus_repair_state_t;

/* Only reads, so the trace of a restart stays. */
esp_err_t motor_bus_repair_ioctl_hub(uint8_t *channels, motor_bus_repair_state_t *state);

/* For a test: each message fails, and nothing goes out. */
void motor_bus_repair_ioctl_silence(float seconds);

#ifdef __cplusplus
}
#endif
