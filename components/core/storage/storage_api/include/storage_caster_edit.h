#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t storage_caster_edit_init(void);

/* Each text has at most 64 characters. The values that are already there cause no write. */
esp_err_t storage_caster_edit_set(const char *host, unsigned port, const char *mountpoint, const char *user, const char *password);

esp_err_t storage_caster_edit_clear(void);

#ifdef __cplusplus
}
#endif
