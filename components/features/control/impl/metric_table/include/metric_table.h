#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    METRIC_TABLE_LATITUDE,
    METRIC_TABLE_LONGITUDE,
    METRIC_TABLE_HEADING,
    METRIC_TABLE_HEIGHT,
    METRIC_TABLE_GROUND_SPEED,
    METRIC_TABLE_FIX,
    METRIC_TABLE_SATELLITES,
    METRIC_TABLE_ACCURACY,
    METRIC_TABLE_CORRECTION_AGE,
    METRIC_TABLE_VOLTS,
    METRIC_TABLE_LEVEL,
    METRIC_TABLE_LEFT_SPEED,
    METRIC_TABLE_RIGHT_SPEED,
    METRIC_TABLE_LEFT_RPM,
    METRIC_TABLE_RIGHT_RPM,
    METRIC_TABLE_BLADE_ON,
    METRIC_TABLE_BLADE_RPM,
    METRIC_TABLE_LOAD,
    METRIC_TABLE_LOAD_0,
    METRIC_TABLE_LOAD_1,
    METRIC_TABLE_MEMORY_FREE,
    METRIC_TABLE_MEMORY_MIN_FREE,
    METRIC_TABLE_MEMORY_LARGEST,
    METRIC_TABLE_MEMORY_USED,
    METRIC_TABLE_SETTINGS_USED,
    METRIC_TABLE_TEMPERATURE,
    METRIC_TABLE_SIGNAL,
    METRIC_TABLE_PHONE_SIGNAL,
    METRIC_TABLE_SENT,
    METRIC_TABLE_RECEIVED,
    METRIC_TABLE_CORRECTIONS_SENT,
    METRIC_TABLE_CORRECTIONS_RECEIVED,
    METRIC_TABLE_METRICS
} metric_table_metric_t;

/* The bytes of one MQTT topic. It has no value of its own in the enum, because the topics are known only while it runs. */
typedef struct {
    const char *topic; /* no dot, and nothing that JSON must escape */
    const char *direction; /* "up" or "down" */
    uint32_t bytes;
} metric_table_topic_t;

/* Seconds between two values. */
unsigned metric_table_period(metric_table_metric_t metric);

/* The name of part n of the catalogue. The index is part 0. NULL after the last one. */
const char *metric_table_part(unsigned n);

/* The next two write JSON of at most 4096 bytes. The caller frees it. NULL without memory. */
char *metric_table_write_part(unsigned n);

/* Writes the metrics whose bit (1 << metric) is in due. NAN: unknown. time is Unix time, or 0 while the clock is not set. */
char *metric_table_write_telemetry(uint32_t boot, double time, uint32_t due, const double value[METRIC_TABLE_METRICS], const metric_table_topic_t *topics, unsigned count);

#ifdef __cplusplus
}
#endif
