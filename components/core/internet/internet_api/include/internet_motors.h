#pragma once

#include <stdbool.h>
#include "internet.h"

#ifdef __cplusplus
extern "C" {
#endif

/* While a motor runs, the repair neither switches the modem off nor its radio on: both disturb the I2C bus of the motors. */
void internet_motors_set(bool running);

#ifdef __cplusplus
}
#endif
