#pragma once
#include <stddef.h>
#include "freertos/FreeRTOS.h"
#define pdTRUE 1
typedef struct sim_queue *QueueHandle_t;
QueueHandle_t xQueueCreate(unsigned length, size_t size);
int xQueueSend(QueueHandle_t queue, const void *item, TickType_t wait);
int xQueueReceive(QueueHandle_t queue, void *item, TickType_t wait);
unsigned uxQueueMessagesWaiting(QueueHandle_t queue);
