#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t control_local_init(void);

/* False after a stop from any side: end the work and give the mower back with control_borrow_release. */
bool control_local_held(void);

void control_local_stop(void);

/* True while the phone or the server drives. */
bool control_local_remote(void);

#ifdef __cplusplus
}
#endif
