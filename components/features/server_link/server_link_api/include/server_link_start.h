#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Logs in to the server when internet, clock and certificate are there, and reports the state of the mower.
 * The second priority and stack are for the connection itself. */
esp_err_t server_link_start_init(unsigned priority, uint32_t stack_size, unsigned mqtt_priority, uint32_t mqtt_stack_size);

#ifdef __cplusplus
}
#endif
