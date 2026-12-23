#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GATEWAY_LINK_VERSION_SIZE 97

esp_err_t gateway_link_version_init(void);

/* <name>,<version>,<commit> of the gateway firmware. False: unknown, and the modem works all the same. */
bool gateway_link_version_read(char out[GATEWAY_LINK_VERSION_SIZE]);

#ifdef __cplusplus
}
#endif
