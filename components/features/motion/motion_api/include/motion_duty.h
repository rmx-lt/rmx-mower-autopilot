#pragma once

#include "motion.h"

#ifdef __cplusplus
extern "C" {
#endif

/* % of the battery voltage, without speed control. The rules of motion_drive hold. */
void motion_duty_set(float left, float right, float blade);

#ifdef __cplusplus
}
#endif
