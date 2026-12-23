#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* For the login to the broker. */

esp_err_t enrollment_login_init(void);

/* The broker ended the TLS connection with an alert, after the mower accepted the certificate of the broker.
 * A lost connection and a timeout are no refusals. After three in a row, the mower also asks for new certificates. */
void enrollment_login_refused(void);

void enrollment_login_worked(void);

#ifdef __cplusplus
}
#endif
