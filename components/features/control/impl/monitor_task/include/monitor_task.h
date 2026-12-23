#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "metric_table_types.h"
#include "stream_table_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The next two come from the task of the streams, and they can wait for a lock of their owner.
 * needed: a bit for each metric of metric_table.h to write. */
typedef void (*monitor_task_read_t)(uint32_t needed, double value[METRIC_TABLE_METRICS]);

/* The clock, or 0 */
typedef double (*monitor_task_clock_t)(void);

/* It frees json. */
typedef void (*monitor_task_send_t)(int side, char *json);

esp_err_t monitor_task_open(unsigned priority, uint32_t stack_size, monitor_task_read_t read, monitor_task_clock_t clock, monitor_task_send_t send);

/* See stream_table_start. */
const char *monitor_task_start(int side, const stream_table_request_t *request, stream_table_count_t count, const char **text);

/* session NULL: all of this side. */
void monitor_task_stop(int side, const char *session);

unsigned monitor_task_used(void);

#ifdef __cplusplus
}
#endif
