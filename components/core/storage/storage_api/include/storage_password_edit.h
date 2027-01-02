#pragma once

#include "storage.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_ARG if it is not 12 to 63 printable characters. Call it only while the motors are off. */
esp_err_t storage_password_edit_set(const char *password);

#ifdef __cplusplus
}
#endif
