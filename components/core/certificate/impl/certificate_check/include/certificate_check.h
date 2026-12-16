#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char name[80];
    uint32_t until; /* Unix time */
} certificate_check_t;

/* text: the private key and the certificates in PEM format. wanted: the name that it must have, NULL for any name of a mower.
 * Returns what is wrong, or NULL. */
const char *certificate_check_read(const char *text, const char *wanted, certificate_check_t *out);

#ifdef __cplusplus
}
#endif
