#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STREAM_TABLE_BUDGET 400 /* values per second, of all streams together */

typedef struct {
    const char *session;
    const char *metrics; /* a JSON array of names */
    int rate;            /* samples per second */
    float hold;          /* seconds without a new request */
} stream_table_request_t;

/* The bytes of MQTT topic n since the start. False: there are less topics. */
typedef bool (*stream_table_count_t)(unsigned n, const char **topic, uint32_t *up, uint32_t *down);

#ifdef __cplusplus
}
#endif
