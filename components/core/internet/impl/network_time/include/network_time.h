#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* After the start of the IP stack. */
esp_err_t network_time_init(void);

/* Asks for the time now, and then every 30 minutes. */
void network_time_ask(void);

#ifdef __cplusplus
}
#endif
