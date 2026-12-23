#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool known;              /* the login of an NTRIP server is stored */
    bool up;                 /* corrections arrive */
    uint32_t seconds;        /* since when */
    const char *error;       /* why no corrections arrive, for people. NULL while they do. Without the address or the login */
    uint32_t sent, received; /* bytes of this connection since the start, without the headers of TCP and IP */
} corrections_status_t;

/* ESP_ERR_INVALID_STATE before corrections_start_init. */
esp_err_t corrections_init(void);

void corrections_read(corrections_status_t *out);

#ifdef __cplusplus
}
#endif
