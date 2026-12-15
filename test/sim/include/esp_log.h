#pragma once
#include "esp_err.h"
#define ESP_LOG_NONE 0
#define esp_log_level_set(tag, level) ((void)0)
#define ESP_LOGE(tag, ...) ((void)tag, sim_printf(__VA_ARGS__), sim_printf("\n"))
#define ESP_LOGW ESP_LOGE
#define ESP_LOGI ESP_LOGE
