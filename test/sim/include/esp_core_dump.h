#pragma once
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
typedef struct { uint32_t mcause; } esp_core_dump_summary_extra_info_t;
typedef struct {
    char exc_task[16];
    uint32_t exc_pc;
    uint8_t app_elf_sha256[10];
    esp_core_dump_summary_extra_info_t ex_info;
} esp_core_dump_summary_t;
esp_err_t esp_core_dump_image_check(void);
esp_err_t esp_core_dump_image_get(size_t *address, size_t *size);
esp_err_t esp_core_dump_image_erase(void);
esp_err_t esp_core_dump_get_panic_reason(char *reason, size_t size);
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t *summary);
