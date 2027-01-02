#pragma once

#include <stdbool.h>
#include "gateway_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Of the modem. Off is the flight mode: the modem runs, without a mobile network. A start of the gateway board switches the radio on. */
void gateway_link_radio_set(bool on);

#ifdef __cplusplus
}
#endif
