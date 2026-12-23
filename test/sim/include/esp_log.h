#pragma once
#include "esp_err.h"
enum { ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO, ESP_LOG_DEBUG };
#define esp_log_level_get(tag) ESP_LOG_INFO
#define esp_log_level_set(tag, level) ((void)0)
#define ESP_LOGE(tag, ...) ((void)tag, sim_printf(__VA_ARGS__), sim_printf("\n"))
#define ESP_LOGW ESP_LOGE
#define ESP_LOGI ESP_LOGE
