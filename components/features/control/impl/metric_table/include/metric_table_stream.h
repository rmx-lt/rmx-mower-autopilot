#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "metric_table_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The metric with this name, or METRIC_TABLE_METRICS */
metric_table_metric_t metric_table_stream_find(const char *name);

/* The topic in the name of a metric of one topic, or NULL. Its rates are the ones of METRIC_TABLE_SENT. */
const char *metric_table_stream_find_topic(const char *name, bool *down);

/* Whether a stream can have so many samples per second. */
bool metric_table_stream_offers(metric_table_metric_t metric, int rate);

/* Writes one value as JSON. NAN: unknown */
void metric_table_stream_write_value(metric_table_metric_t metric, double value, char *out, size_t size);

#ifdef __cplusplus
}
#endif
