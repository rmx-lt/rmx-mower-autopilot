#pragma once

#include "storage.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float settings, identity; /* %. NAN: unknown */
} storage_fill_t;

/* How full each area is. It reads no flash. */
storage_fill_t storage_fill_read(void);

#ifdef __cplusplus
}
#endif
