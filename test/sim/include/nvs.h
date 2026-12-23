#pragma once
#include "esp_err.h"
typedef uint32_t nvs_handle_t;
#define NVS_READWRITE 1
#define NVS_DEFAULT_PART_NAME "nvs"
typedef struct { size_t used_entries, total_entries; } nvs_stats_t;
esp_err_t nvs_get_stats(const char *partition, nvs_stats_t *out);
esp_err_t nvs_open_from_partition(const char *partition, const char *space, int mode, nvs_handle_t *out);
esp_err_t nvs_erase_key(nvs_handle_t nvs, const char *key);
esp_err_t nvs_get_u32(nvs_handle_t nvs, const char *key, uint32_t *out);
esp_err_t nvs_set_u32(nvs_handle_t nvs, const char *key, uint32_t value);
esp_err_t nvs_get_str(nvs_handle_t nvs, const char *key, char *out, size_t *size);
esp_err_t nvs_set_str(nvs_handle_t nvs, const char *key, const char *value);
esp_err_t nvs_get_blob(nvs_handle_t nvs, const char *key, void *out, size_t *size);
esp_err_t nvs_set_blob(nvs_handle_t nvs, const char *key, const void *value, size_t size);
esp_err_t nvs_commit(nvs_handle_t nvs);
