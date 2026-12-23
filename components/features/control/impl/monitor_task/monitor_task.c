#include "monitor_task.h"
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "stream_table.h"

#define TICK_MS (1000 / STREAM_TABLE_TICKS)
#define MESSAGES 32 /* more of them in one tick wait for the next one */

static SemaphoreHandle_t s_mutex; /* the next three. Its holder takes no other lock */
static stream_table_t s_table;
static stream_table_count_t s_count;
static bool s_running;
static unsigned s_priority;
static uint32_t s_stack_size;
static monitor_task_read_t s_read;
static monitor_task_clock_t s_clock;
static monitor_task_send_t s_send;

static void lock(void) { xSemaphoreTake(s_mutex, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mutex); }

static bool work(void)
{
    double value[METRIC_TABLE_METRICS] = {0};
    struct { int side; char *json; } message[MESSAGES];
    unsigned count = 0;
    lock();
    const uint32_t needed = stream_table_next(&s_table);
    unlock();
    s_read(needed, value);
    const double now = s_clock();
    lock();
    stream_table_add(&s_table, value, s_count, now);
    while (count < MESSAGES && (message[count].json = stream_table_take(&s_table, &message[count].side))) count++;
    s_running = s_table.first;
    const bool more = s_running;
    unlock();
    for (unsigned i = 0; i < count; i++) s_send(message[i].side, message[i].json);
    return more;
}

/* A late sample comes at once, so that the numbers of the samples stay right. */
static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    do xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS));
    while (work());
    vTaskDelete(NULL);
}

esp_err_t monitor_task_open(unsigned priority, uint32_t stack_size, monitor_task_read_t read, monitor_task_clock_t clock, monitor_task_send_t send)
{
    if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
    s_priority = priority;
    s_stack_size = stack_size;
    s_read = read;
    s_clock = clock;
    s_send = send;
    return s_mutex ? ESP_OK : ESP_ERR_NO_MEM;
}

const char *monitor_task_start(int side, const stream_table_request_t *request, stream_table_count_t count, const char **text)
{
    TaskHandle_t task;
    lock();
    if (count) s_count = count;
    const char *error = stream_table_start(&s_table, side, request, s_count, text);
    if (!error && !s_running) {
        s_running = xTaskCreate(run, "monitor", s_stack_size, NULL, s_priority, &task) == pdPASS;
        if (!s_running) {
            stream_table_stop(&s_table, side, request->session);
            *text = "Not enough memory";
            error = "failed";
        }
    }
    unlock();
    return error;
}

void monitor_task_stop(int side, const char *session)
{
    lock();
    stream_table_stop(&s_table, side, session);
    unlock();
}

unsigned monitor_task_used(void)
{
    lock();
    const unsigned used = stream_table_used(&s_table);
    unlock();
    return used;
}
