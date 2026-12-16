#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t control_local_init(void);

/* Keeps the phone and the server away from the motors and the flash until control_local_release.
 * False while one of them drives. */
bool control_local_take(void);

void control_local_release(void);

/* False after a stop from any side: end the work and release. */
bool control_local_held(void);

void control_local_stop(void);

/* True while the phone or the server drives. */
bool control_local_remote(void);

#ifdef __cplusplus
}
#endif
