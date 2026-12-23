#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_CERTIFICATE_MAX 8192

esp_err_t storage_certificate_init(void);

/* The caller frees the text, and never prints it. NULL if none is stored. */
char *storage_certificate_get(void);

/* Call it only while the motors are off. After an error, the old one stays. */
esp_err_t storage_certificate_set(const char *text);

#ifdef __cplusplus
}
#endif
