#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { GATEWAY_LINK_POWER_UNKNOWN, GATEWAY_LINK_POWER_OFF, GATEWAY_LINK_POWER_ON } gateway_link_power_t;

esp_err_t gateway_link_power_init(void);

/* Of the modem. Unknown until the gateway board answers. */
gateway_link_power_t gateway_link_power_read(void);

#ifdef __cplusplus
}
#endif
