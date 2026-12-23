#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t modem_test_init(void);

void modem_test_start(void);

/* Call it every 20 ms. It prints the steps and the result, and is false after the end. */
bool modem_test_continue(void);

void modem_test_stop(void);

#ifdef __cplusplus
}
#endif
