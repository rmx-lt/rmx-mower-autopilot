#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call it first: the server gets no line from before. */
esp_err_t logbook_start_init(void);

#ifdef __cplusplus
}
#endif
