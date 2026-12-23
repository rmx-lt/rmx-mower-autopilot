#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_CASTER_TEXT 65 /* with the zero at the end */

/* The NTRIP server that gives the corrections. It holds a password: never print it. */
typedef struct {
    char host[STORAGE_CASTER_TEXT], mountpoint[STORAGE_CASTER_TEXT], user[STORAGE_CASTER_TEXT], password[STORAGE_CASTER_TEXT];
    unsigned port;
} storage_caster_t;

esp_err_t storage_caster_init(void);

/* False: none is stored. */
bool storage_caster_get(storage_caster_t *out);

/* It changes with each other login that is stored, and when the login is removed. */
unsigned storage_caster_count(void);

#ifdef __cplusplus
}
#endif
