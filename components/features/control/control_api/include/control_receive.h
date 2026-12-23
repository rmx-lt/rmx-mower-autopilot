#pragma once

#include "control.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ESP_ERR_INVALID_STATE before control_start_init. */
esp_err_t control_receive_init(void);

/* The types are the ones of wiki Mower-Protocol, for example "cmd". */
void control_receive_message(control_side_t side, const char *type, const char *json);

#ifdef __cplusplus
}
#endif
