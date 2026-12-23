#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_PASSWORD_SIZE 64

esp_err_t storage_password_init(void);

/* ESP_ERR_NOT_FOUND if none is stored. Never print it. */
esp_err_t storage_password_get(char out[STORAGE_PASSWORD_SIZE]);

#ifdef __cplusplus
}
#endif
