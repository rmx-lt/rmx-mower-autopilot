#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned waiting; /* lines for the server */
    unsigned lost;    /* since the start: too many at once, or too long without a connection */
} logbook_count_t;

esp_err_t logbook_count_init(void);

logbook_count_t logbook_count_read(void);

#ifdef __cplusplus
}
#endif
