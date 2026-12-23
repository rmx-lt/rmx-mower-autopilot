#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the server knows this mower by. In its own partition, together with the certificate of the link. */

#define STORAGE_LOGIN_MAX 4096

esp_err_t storage_identity_init(void);

/* The private key in PEM format. The caller frees the texts, and never prints the key. NULL if none is stored. */
char *storage_identity_get_key(void);

char *storage_identity_get_login(void);

/* Call these only while the motors are off. After an error, the old ones stay. */
esp_err_t storage_identity_set_key(const char *key);

/* Both certificates change together, or none of them. */
esp_err_t storage_identity_set(const char *login, const char *link);

#ifdef __cplusplus
}
#endif
