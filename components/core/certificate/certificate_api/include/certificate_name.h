#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CERTIFICATE_NAME_SIZE 80

esp_err_t certificate_name_init(void);

/* The name in the stored certificate, empty if none is stored. It does not wait. */
void certificate_name_read(char out[CERTIFICATE_NAME_SIZE]);

#ifdef __cplusplus
}
#endif
