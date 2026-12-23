#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Start with all zero. It holds a private key: never print the text. */
typedef struct {
    char *text;
    size_t size;
    int part, parts;
} certificate_edit_t;

esp_err_t certificate_edit_init(void);

/* Part 1 starts again. False if the part is out of order or the text gets too long: then all parts are dropped. */
bool certificate_edit_add(certificate_edit_t *edit, int part, int parts, const char *text);

void certificate_edit_drop(certificate_edit_t *edit);

/* Replaces the certificate of the link and drops the parts. The name must stay. ESP_ERR_INVALID_ARG if it is not usable, and why says what is wrong.
 * Writes the flash, which stops both cores for a moment: call it only while the motors are off. */
esp_err_t certificate_edit_save(certificate_edit_t *edit, const char **why);

#ifdef __cplusplus
}
#endif
