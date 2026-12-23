#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CONNECTION_MEMORY_LOGIN,   /* at the server */
    CONNECTION_MEMORY_LINK,    /* a phone on the direct link */
    CONNECTION_MEMORY_REQUEST, /* for a code or a certificate */
    CONNECTION_MEMORY_KINDS,
} connection_memory_kind_t;

esp_err_t connection_memory_init(void);

/* Before a connection starts. False: there is not enough memory, or one of this kind starts already.
 * After true, call connection_memory_release when it is open or when it failed. */
bool connection_memory_take(connection_memory_kind_t kind);
void connection_memory_release(connection_memory_kind_t kind);

#ifdef __cplusplus
}
#endif
