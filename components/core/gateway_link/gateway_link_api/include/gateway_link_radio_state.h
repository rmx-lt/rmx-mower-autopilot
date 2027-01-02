#pragma once

#include <stdbool.h>
#include "gateway_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What was last asked for, not an answer of the gateway board. */
bool gateway_link_radio_state_read(void);

#ifdef __cplusplus
}
#endif
