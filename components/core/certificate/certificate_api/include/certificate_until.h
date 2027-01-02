#pragma once

#include <stdint.h>
#include "certificate.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The end of the stored certificate in Unix time, 0 if none is stored. */
uint32_t certificate_until_read(void);

#ifdef __cplusplus
}
#endif
