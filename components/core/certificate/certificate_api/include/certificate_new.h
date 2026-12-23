#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The certificates that the server gives for a one-time code: the login certificate and the one of the direct link. */

esp_err_t certificate_new_init(void);

/* One of the two is missing or ended. now is Unix time, 0 while the clock is not set. */
bool certificate_new_needed(uint32_t now);

/* A certificate request for the key of this mower, in PEM format. The caller frees it. NULL without memory. */
char *certificate_new_request(void);

/* Replaces both. Returns what is wrong, or NULL. link holds a private key: never print it.
 * Writes the flash, which stops both cores for a moment: call it only while the motors are off. */
const char *certificate_new_save(const char *name, const char *login, const char *link, uint32_t now);

#ifdef __cplusplus
}
#endif
