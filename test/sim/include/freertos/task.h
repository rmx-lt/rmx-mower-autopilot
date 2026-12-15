#pragma once
#include "freertos/FreeRTOS.h"
typedef void *TaskHandle_t;
int xTaskCreatePinnedToCore(void (*run)(void *), const char *name, uint32_t stack, void *arg, unsigned priority, TaskHandle_t *out, int core);
#define xTaskCreate(run, name, stack, arg, priority, out) xTaskCreatePinnedToCore(run, name, stack, arg, priority, out, 0)
TickType_t xTaskGetTickCount(void);
void vTaskDelay(TickType_t ticks);
int xTaskDelayUntil(TickType_t *wake, TickType_t period);
