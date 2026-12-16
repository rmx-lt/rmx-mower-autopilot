#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t certificate_text_init(void);

/* The key and the certificates in PEM format, NULL if none is stored. The caller frees it, and never prints it. */
char *certificate_text_read(void);

#ifdef __cplusplus
}
#endif
