#pragma once

#include "storage_settings.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const char *name;
    float min;
    float max;
    float initial;
} storage_list_item_t;

esp_err_t storage_list_init(void);

storage_list_item_t storage_list_item(storage_setting_t id);

#ifdef __cplusplus
}
#endif
