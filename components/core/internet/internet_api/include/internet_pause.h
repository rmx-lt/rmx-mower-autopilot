#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Gives the modem to one other user. */

esp_err_t internet_pause_init(void);

void internet_pause_begin(void);

/* From now on, the modem belongs to the caller. After a start of the modem this takes up to 3 minutes. */
bool internet_pause_ready(void);

/* The modem restarts and the mower goes online again. */
void internet_pause_end(void);

#ifdef __cplusplus
}
#endif
