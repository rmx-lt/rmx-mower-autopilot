#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SYSTEM_METER_TASKS 32
#define SYSTEM_METER_CORES 2

typedef struct {
    char name[16];
    int core; /* negative: both */
    unsigned priority;
    float cpu;           /* % of one core since the measurement before */
    uint32_t stack_free; /* bytes, the least since its start */
} system_meter_task_t;

typedef struct {
    uint32_t total, free, min_free, largest; /* bytes */
} system_meter_memory_t;

typedef struct {
    float temperature;              /* of the chip, degrees Celsius. NAN: unknown */
    float load[SYSTEM_METER_CORES]; /* % since the measurement before */
    system_meter_memory_t internal, external;
    unsigned count;                                /* of all tasks */
    system_meter_task_t tasks[SYSTEM_METER_TASKS]; /* the ones with the least free stack, that one first */
} system_meter_t;

/* It stops both cores for about 1 ms, so call it every few seconds and not for each question.
 * NULL without memory. The caller frees it. Only one task calls it. */
system_meter_t *system_meter_read(void);

/* The reasons of wiki Mower-Protocol, section 8.1. */
const char *system_meter_ioctl_reset(void);

#ifdef __cplusplus
}
#endif
