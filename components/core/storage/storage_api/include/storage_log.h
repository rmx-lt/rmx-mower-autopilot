#pragma once

#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t storage_log_init(void);

/* Replaces the last record by head and body, one after the other. It takes up to some seconds and stops both cores
 * again and again: call it only while the motors are off. */
esp_err_t storage_log_save(const void *head, size_t head_size, const void *body, size_t body_size);

esp_err_t storage_log_load(size_t offset, void *out, size_t size);

#ifdef __cplusplus
}
#endif
