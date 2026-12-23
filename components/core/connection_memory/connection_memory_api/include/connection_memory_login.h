#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* For the owner of the login at the server. */
esp_err_t connection_memory_login_init(void);

/* While the login waits, a new phone must leave the memory for it. */
void connection_memory_login_want(bool wanted);

#ifdef __cplusplus
}
#endif
