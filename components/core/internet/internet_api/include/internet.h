#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t internet_init(void);

/* A public host was reached by its name, and the connection is still open. */
bool internet_is_online(void);

#ifdef __cplusplus
}
#endif
