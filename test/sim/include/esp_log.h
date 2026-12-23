#pragma once
/* Version 1 of the log of ESP-IDF, without colors */
#include <stdarg.h>
#include <stddef.h>
#include "esp_err.h"
enum { ESP_LOG_NONE, ESP_LOG_ERROR, ESP_LOG_WARN, ESP_LOG_INFO, ESP_LOG_DEBUG };
typedef int (*vprintf_like_t)(const char *format, va_list values);
vprintf_like_t esp_log_set_vprintf(vprintf_like_t function);
void sim_log(const char *tag, const char *format, ...);
unsigned long sim_log_time(void);
#define esp_log_level_set(tag, level) ((void)0)
#define SIM_LOG(letter, tag, format, ...) sim_log(tag, letter " (%lu) %s: " format "\n", sim_log_time(), tag __VA_OPT__(,) __VA_ARGS__)
#define ESP_LOGE(tag, format, ...) SIM_LOG("E", tag, format __VA_OPT__(,) __VA_ARGS__)
#define ESP_LOGW(tag, format, ...) SIM_LOG("W", tag, format __VA_OPT__(,) __VA_ARGS__)
#define ESP_LOGI(tag, format, ...) SIM_LOG("I", tag, format __VA_OPT__(,) __VA_ARGS__)
