#pragma once
#include "freertos/FreeRTOS.h"
#define portMAX_DELAY 0xFFFFFFFF
typedef struct sim_mutex *SemaphoreHandle_t;
SemaphoreHandle_t xSemaphoreCreateMutex(void);
int xSemaphoreTake(SemaphoreHandle_t mutex, TickType_t wait);
int xSemaphoreGive(SemaphoreHandle_t mutex);
