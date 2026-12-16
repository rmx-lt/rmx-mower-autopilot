#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum { CONTROL_NONE, CONTROL_SERVER, CONTROL_LINK, CONTROL_SIDES } control_side_t;

/* Type and data of one message. It must return at once, and copy what it needs: the motors wait for it. */
typedef void (*control_send_t)(const char *type, const char *json);

/* Starts the transport of what control_send_t took. It comes every 20 ms, and it can wait without holding up a stop. */
typedef void (*control_wake_t)(void);

/* ESP_ERR_INVALID_STATE before control_start_init. */
esp_err_t control_init(void);

void control_open(control_side_t side, control_send_t send, control_wake_t wake);

/* The link to this side is lost. */
void control_close(control_side_t side);

/* The types are the ones of wiki Mower-Protocol, for example "cmd". */
void control_receive(control_side_t side, const char *type, const char *json);

#ifdef __cplusplus
}
#endif
