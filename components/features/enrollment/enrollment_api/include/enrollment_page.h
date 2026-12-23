#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t enrollment_page_init(void);

/* The page for the person, in HTML. Each call means that a person has it open now. The caller frees it. NULL without memory. */
char *enrollment_page_open(void);

#ifdef __cplusplus
}
#endif
