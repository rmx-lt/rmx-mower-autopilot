#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The motors must be off for all functions that write: begin, write, select and confirm. */
esp_err_t storage_firmware_init(void);

/* Of the free place, in bytes. */
size_t storage_firmware_size(void);

esp_err_t storage_firmware_begin(void);

esp_err_t storage_firmware_write(const void *data, size_t size);

/* Ends the writing. ESP_ERR_INVALID_ARG if the image is damaged. It does not check the signature. */
esp_err_t storage_firmware_finish(void);

/* Ends the writing without a use. */
void storage_firmware_drop(void);

/* The next restart starts the finished firmware on trial. */
esp_err_t storage_firmware_select(void);

/* While it is true, each restart brings the firmware before back. */
bool storage_firmware_is_on_trial(void);

esp_err_t storage_firmware_confirm(void);

#ifdef __cplusplus
}
#endif
