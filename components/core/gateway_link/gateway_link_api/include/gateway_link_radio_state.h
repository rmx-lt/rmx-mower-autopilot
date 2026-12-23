#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t gateway_link_radio_state_init(void);

/* What was last asked for, not an answer of the gateway board. */
bool gateway_link_radio_state_read(void);

#ifdef __cplusplus
}
#endif
