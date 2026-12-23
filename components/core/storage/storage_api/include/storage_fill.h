#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float settings, identity; /* %. NAN: unknown */
} storage_fill_t;

esp_err_t storage_fill_init(void);

/* How full each area is. It reads no flash. */
storage_fill_t storage_fill_read(void);

#ifdef __cplusplus
}
#endif
