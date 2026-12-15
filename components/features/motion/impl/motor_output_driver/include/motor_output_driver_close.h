#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* Needs no I2C: it works while the bus hangs. */
void motor_output_driver_close(void);

#ifdef __cplusplus
}
#endif
