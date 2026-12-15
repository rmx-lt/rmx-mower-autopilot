#pragma once

#include "storage_settings.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t storage_edit_init(void);

/* ESP_ERR_INVALID_ARG if the value is out of range. Writes the flash, which stops both cores for a moment:
 * call it only while the motors are off. */
esp_err_t storage_edit_set(storage_setting_t id, float value);

#ifdef __cplusplus
}
#endif
