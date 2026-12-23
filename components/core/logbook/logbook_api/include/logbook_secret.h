#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* LOGIN: user and password together, as HTTP sends them. They are removed in this order: a password can hold the user name in it */
typedef enum { LOGBOOK_WIFI_PASSWORD, LOGBOOK_NTRIP_LOGIN, LOGBOOK_NTRIP_PASSWORD, LOGBOOK_NTRIP_USER, LOGBOOK_SECRETS } logbook_secret_t;

esp_err_t logbook_secret_init(void);

/* From now on, the server gets no line with this text. Call it before anything can log the text. The old one is forgotten.
 * Keys, certificates and one-time codes do not need it: they have a form that is always removed. */
void logbook_secret_set(logbook_secret_t which, const char *text);

#ifdef __cplusplus
}
#endif
