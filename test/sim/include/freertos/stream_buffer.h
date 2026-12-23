#pragma once
#include <stddef.h>
#include "freertos/FreeRTOS.h"
typedef struct sim_stream *StreamBufferHandle_t;
StreamBufferHandle_t xStreamBufferCreate(size_t size, size_t trigger);
size_t xStreamBufferSend(StreamBufferHandle_t stream, const void *data, size_t size, TickType_t wait);
size_t xStreamBufferReceive(StreamBufferHandle_t stream, void *out, size_t size, TickType_t wait);
int xStreamBufferReset(StreamBufferHandle_t stream);
