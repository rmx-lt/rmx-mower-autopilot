#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool online; /* a public host was reached by its name, and the connection is still open */
    uint32_t seconds; /* since when */
    int signal_dbm; /* read once a minute. 0: not known */
    uint32_t sent, received; /* IP bytes on the mobile connection since the start of the mower */
    const char *error; /* why it is offline, for people. NULL: no error */
} internet_status_t;

esp_err_t internet_init(void);

void internet_read(internet_status_t *out);

#ifdef __cplusplus
}
#endif
