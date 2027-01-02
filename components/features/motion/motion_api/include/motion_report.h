#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What can disturb the bus */
typedef struct {
    float volts;
    int signal_dbm; /* 0: not known */
    bool online;
    uint32_t seconds; /* since when it is online or offline */
} motion_report_around_t;

/* Use every function of this header from one task only. */
esp_err_t motion_report_init(void);

/* Call it about 50 times per second. It writes the failures of the I2C bus into the log, and can wait for the console. */
void motion_report_step(const motion_report_around_t *now);

/* The counters since the start, as one line */
void motion_report_write(char *out, size_t size);

#ifdef __cplusplus
}
#endif
