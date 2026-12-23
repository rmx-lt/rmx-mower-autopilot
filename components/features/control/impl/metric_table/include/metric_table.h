#pragma once

#include <stdint.h>
#include "metric_table_types.h"

#ifdef __cplusplus
extern "C" {
#endif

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
