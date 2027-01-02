#pragma once

#include <stdint.h>
#include "gateway_link.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Returns at once. 1 to 5000 ms, and what a time does to the modem is on wiki Mower-Gateway-SIM7600. */
void gateway_link_power_key_press(uint16_t ms);

#ifdef __cplusplus
}
#endif
