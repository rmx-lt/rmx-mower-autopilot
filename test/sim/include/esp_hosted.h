#pragma once
#include <stdint.h>
#define ESP_HOSTED_VERSION_MAJOR_1 2
#define ESP_HOSTED_VERSION_MINOR_1 13
#define ESP_HOSTED_VERSION_PATCH_1 1
typedef struct { uint32_t major1, minor1, patch1; } esp_hosted_coprocessor_fwver_t;
int esp_hosted_get_coprocessor_fwversion(esp_hosted_coprocessor_fwver_t *out);
