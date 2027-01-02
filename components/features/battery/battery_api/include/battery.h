#pragma once

#include <stdbool.h>
#include "battery_last.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Call it about 10 times per second, from one task. The level follows the voltage only while motors_on is false. */
esp_err_t battery_update(bool motors_on);

#ifdef __cplusplus
}
#endif
