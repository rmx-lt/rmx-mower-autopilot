#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t gateway_link_power_key_init(void);

/* Returns at once. 1 to 5000 ms, and what a time does to the modem is on wiki Mower-Gateway-SIM7600. */
void gateway_link_power_key_press(uint16_t ms);

#ifdef __cplusplus
}
#endif
