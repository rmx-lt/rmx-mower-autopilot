#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* It waits for the Wi-Fi chip. ESP_ERR_NOT_FOUND without a stored password. */
esp_err_t direct_link_init(void);

#ifdef __cplusplus
}
#endif
