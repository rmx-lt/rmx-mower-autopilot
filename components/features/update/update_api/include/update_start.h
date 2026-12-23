#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* key_sha256: the fingerprint of the key that signs new versions, in hex. Empty: every update is refused. */
esp_err_t update_start_init(const char *key_sha256, unsigned priority, uint32_t stack_size);

#ifdef __cplusplus
}
#endif
