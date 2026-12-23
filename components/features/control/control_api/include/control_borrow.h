#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t control_borrow_init(void);

/* Keeps everybody else away from the motors and the flash until control_borrow_release.
 * False while the phone, the server or another borrower has the mower. */
bool control_borrow_take(void);

void control_borrow_release(void);

#ifdef __cplusplus
}
#endif
