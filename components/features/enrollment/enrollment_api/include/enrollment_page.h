#pragma once

#include "enrollment.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The page for the person, in HTML. Each call means that a person has it open now. The caller frees it. NULL without memory. */
char *enrollment_page_open(void);

#ifdef __cplusplus
}
#endif
