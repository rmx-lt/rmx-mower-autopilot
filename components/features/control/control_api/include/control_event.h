#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t control_event_init(void);

/* The oldest event that the server does not have yet, also from before a restart. JSON, the caller frees it. NULL: none */
char *control_event_read(uint32_t *number);

/* The server has it. */
void control_event_remove(uint32_t number);

#ifdef __cplusplus
}
#endif
