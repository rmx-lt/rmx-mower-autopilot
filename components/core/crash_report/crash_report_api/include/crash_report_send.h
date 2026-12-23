#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char sha256[65];
    uint32_t size;
    char elf_sha256[65]; /* its start */
    char task[17];
    char reason[201];
} crash_report_send_info_t;

/* ESP_ERR_INVALID_STATE before crash_report_start_init. */
esp_err_t crash_report_send_init(void);

/* The next three are for one task. NULL: there is no report. */
const crash_report_send_info_t *crash_report_send_info(void);

esp_err_t crash_report_send_read(uint32_t offset, void *out, size_t size);

/* It stops both cores for moments: nobody may drive. */
esp_err_t crash_report_send_erase(void);

#ifdef __cplusplus
}
#endif
