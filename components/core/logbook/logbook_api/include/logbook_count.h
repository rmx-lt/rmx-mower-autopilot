#pragma once

#include "logbook.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    unsigned waiting; /* lines for the server */
    unsigned lost;    /* since the start: too many at once, or too long without a connection */
} logbook_count_t;

logbook_count_t logbook_count_read(void);

#ifdef __cplusplus
}
#endif
