#pragma once

#include "control_side.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The types are the ones of wiki Mower-Protocol, for example "cmd". */
void control_receive_message(control_side_t side, const char *type, const char *json);

#ifdef __cplusplus
}
#endif
