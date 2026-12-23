#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "metric_table_types.h"
#include "stream_table_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STREAM_TABLE_TICKS 100 /* per second */

typedef struct stream stream_t;

/* Start with all zero. */
typedef struct {
    stream_t *first;
    uint32_t tick;
} stream_table_t;

/* Starts a stream, or keeps the same one running. Returns the error code of the answer and a text for people, or NULL.
 * count can be NULL: no topics. */
const char *stream_table_start(stream_table_t *table, int side, const stream_table_request_t *request, stream_table_count_t count, const char **text);

/* session NULL: all of this side. */
void stream_table_stop(stream_table_t *table, int side, const char *session);

unsigned stream_table_used(const stream_table_t *table);

/* Call it once for each tick, and then add. Returns a bit for each metric that a stream needs now. */
uint32_t stream_table_next(stream_table_t *table);

/* Takes the samples of this tick. time is Unix time, or 0 while the clock is not set. */
void stream_table_add(stream_table_t *table, const double value[METRIC_TABLE_METRICS], stream_table_count_t count, double time);

/* A message that is ready, and the side that it is for. The caller frees it. NULL: no more. */
char *stream_table_take(stream_table_t *table, int *side);

#ifdef __cplusplus
}
#endif
