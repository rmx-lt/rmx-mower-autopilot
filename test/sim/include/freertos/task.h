#pragma once
#include "freertos/FreeRTOS.h"
typedef void *TaskHandle_t;
int xTaskCreatePinnedToCore(void (*run)(void *), const char *name, uint32_t stack, void *arg, unsigned priority, TaskHandle_t *out, int core);
#define xTaskCreate(run, name, stack, arg, priority, out) xTaskCreatePinnedToCore(run, name, stack, arg, priority, out, 0)
typedef struct {
    TaskHandle_t xHandle;
    const char *pcTaskName;
    unsigned xTaskNumber, uxBasePriority;
    uint32_t ulRunTimeCounter, usStackHighWaterMark;
    int xCoreID;
} TaskStatus_t;
unsigned uxTaskGetNumberOfTasks(void);
unsigned uxTaskGetSystemState(TaskStatus_t *out, unsigned room, uint32_t *us);
TaskHandle_t xTaskGetIdleTaskHandleForCore(int core);
TickType_t xTaskGetTickCount(void);
void vTaskDelete(TaskHandle_t task); /* only NULL */
void vTaskDelay(TickType_t ticks);
int xTaskDelayUntil(TickType_t *wake, TickType_t period);
