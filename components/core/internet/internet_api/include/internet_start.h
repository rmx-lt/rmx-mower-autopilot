#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Restarts the modem and goes online in the background, which takes about a minute. The modem task gives the bytes of the modem to the
   IP stack, and the bridge link keeps them for 350 ms only. */
esp_err_t internet_start_init(unsigned priority, uint32_t stack_size, unsigned modem_priority, uint32_t modem_stack_size);

#ifdef __cplusplus
}
#endif
