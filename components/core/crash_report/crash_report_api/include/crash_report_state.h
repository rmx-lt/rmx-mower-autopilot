#pragma once

#include <stdbool.h>
#include "crash_report.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The mower holds a report. */
bool crash_report_state_exists(void);

#ifdef __cplusplus
}
#endif
