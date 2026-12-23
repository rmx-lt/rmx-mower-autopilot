#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CERTIFICATE_CHECK_DOMAIN ".direct.rmx.lt"

typedef struct {
    char name[80];
    uint32_t until; /* Unix time */
} certificate_check_t;

/* text: the private key and the certificates in PEM format. wanted: the name that it must have, NULL for any name of a mower.
 * Returns what is wrong, or NULL. */
const char *certificate_check_read(const char *text, const char *wanted, certificate_check_t *out);

/* The same for a login certificate: text has the certificates only, and key is the private key of the mower. name is the name of the mower, NULL for any. */
const char *certificate_check_read_login(const char *text, const char *key, const char *name, certificate_check_t *out);

#ifdef __cplusplus
}
#endif
