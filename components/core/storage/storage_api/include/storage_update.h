#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The update from its command to its final answer. It stays over a restart. */
typedef struct {
    char id[65];       /* of the command, empty: no update is open */
    char version[32];  /* that the command wants */
    char before[32];   /* the version that ran at the command */
    char previous[32]; /* the version before the last good update, or empty */
    bool restarted;    /* into the new version */
} storage_update_t;

esp_err_t storage_update_init(void);

/* All zero if none was stored. */
void storage_update_get(storage_update_t *out);

/* Call it only while the motors are off. */
esp_err_t storage_update_set(const storage_update_t *update);

#ifdef __cplusplus
}
#endif
