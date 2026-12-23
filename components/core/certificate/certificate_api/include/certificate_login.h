#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The login certificate of the mower with its key, for the login to the server. */

#define CERTIFICATE_LOGIN_NAME_SIZE 80

typedef struct {
    char name[CERTIFICATE_LOGIN_NAME_SIZE]; /* of the mower */
    char *certificate, *key;          /* PEM. Never print them */
} certificate_login_t;

esp_err_t certificate_login_init(void);

/* When it ends, in Unix time. 0: none is stored. */
uint32_t certificate_login_until(void);

/* It changes when a new one is stored. */
unsigned certificate_login_count(void);

/* False: none is usable, or there is no memory. */
bool certificate_login_read(certificate_login_t *out);

void certificate_login_free(certificate_login_t *login);

#ifdef __cplusplus
}
#endif
