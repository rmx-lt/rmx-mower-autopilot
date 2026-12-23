#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { LOGBOOK_ERROR = 1, LOGBOOK_WARNING, LOGBOOK_INFO, LOGBOOK_DEBUG } logbook_level_t;

esp_err_t logbook_level_init(void);

/* After so many seconds it is LOGBOOK_WARNING again, as after a start. 0: it stays. USB shows all lines at each level. */
void logbook_level_set(logbook_level_t level, unsigned seconds);

logbook_level_t logbook_level_read(void);

#ifdef __cplusplus
}
#endif
