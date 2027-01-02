#pragma once

#include <stdint.h>
#include "control.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The oldest event that the server does not have yet, also from before a restart. JSON, the caller frees it. NULL: none */
char *control_event_read(uint32_t *number);

/* The server has it. */
void control_event_remove(uint32_t number);

#ifdef __cplusplus
}
#endif
