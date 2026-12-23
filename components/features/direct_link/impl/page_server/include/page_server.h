#pragma once

#include <net/if.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The page of the mower on port 80 of one network. It has no other address. */
esp_err_t page_server_start(struct ifreq *network, unsigned priority);

#ifdef __cplusplus
}
#endif
