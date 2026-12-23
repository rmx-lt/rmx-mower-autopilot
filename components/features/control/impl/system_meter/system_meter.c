#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "driver/temperature_sensor.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "system_meter.h"

#define SPARE 4 /* tasks that start between the count and the reading */

typedef struct {
    unsigned number;
    uint32_t us;
} used_t;

static const char *TAG = "meter";
static used_t *s_before; /* what each task had used at the measurement before */
static unsigned s_count_before;
static uint32_t s_us_before;

static float read_temperature(void)
{
    static temperature_sensor_handle_t sensor;
    if (!sensor) {
        const temperature_sensor_config_t config = TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10, 80);
        if (temperature_sensor_install(&config, &sensor) != ESP_OK) return NAN;
        if (temperature_sensor_enable(sensor) != ESP_OK) {
            temperature_sensor_uninstall(sensor);
            sensor = NULL;
            return NAN;
        }
    }
    float out;
    return temperature_sensor_get_celsius(sensor, &out) == ESP_OK ? out : NAN;
}

static system_meter_memory_t read_memory(uint32_t kind)
{
    multi_heap_info_t heap;
    heap_caps_get_info(&heap, kind | MALLOC_CAP_8BIT);
    return (system_meter_memory_t){heap_caps_get_total_size(kind | MALLOC_CAP_8BIT), heap.total_free_bytes, heap.minimum_free_bytes, heap.largest_free_block};
}

/* The counters are 32 bits of microseconds, so the difference is right also after they start again from 0. */
static uint32_t used_since(const TaskStatus_t *task)
{
    for (unsigned i = 0; i < s_count_before; i++) if (s_before[i].number == task->xTaskNumber) return task->ulRunTimeCounter - s_before[i].us;
    return task->ulRunTimeCounter;
}

static int by_stack(const void *a, const void *b)
{
    const TaskStatus_t *x = a, *y = b;
    return (x->usStackHighWaterMark > y->usStackHighWaterMark) - (x->usStackHighWaterMark < y->usStackHighWaterMark);
}

static void take(system_meter_t *out, const TaskStatus_t *task, unsigned count, uint32_t us)
{
    const float whole = us > s_us_before ? us - s_us_before : us - s_us_before + 1.0f;
    out->count = count;
    for (int core = 0; core < SYSTEM_METER_CORES; core++) out->load[core] = NAN;
    for (unsigned i = 0; i < count; i++) {
        const float cpu = fminf(100, 100 * used_since(&task[i]) / whole);
        for (int core = 0; core < SYSTEM_METER_CORES; core++) {
            if (task[i].xHandle == xTaskGetIdleTaskHandleForCore(core)) out->load[core] = 100 - cpu;
        }
        if (i >= SYSTEM_METER_TASKS) continue;
        system_meter_task_t *t = &out->tasks[i];
        strlcpy(t->name, task[i].pcTaskName, sizeof t->name);
        t->core = task[i].xCoreID < SYSTEM_METER_CORES ? task[i].xCoreID : -1;
        t->priority = task[i].uxBasePriority;
        t->cpu = cpu;
        t->stack_free = task[i].usStackHighWaterMark;
    }
}

/* Keeps what each task has used. Without memory, the next measurement counts from the start of each task. */
static void remember(const TaskStatus_t *task, unsigned count, uint32_t us)
{
    free(s_before);
    s_before = malloc(count * sizeof *s_before);
    s_count_before = s_before ? count : 0;
    s_us_before = s_before ? us : 0;
    for (unsigned i = 0; i < s_count_before; i++) s_before[i] = (used_t){task[i].xTaskNumber, task[i].ulRunTimeCounter};
}

system_meter_t *system_meter_read(void)
{
    static int64_t longest;
    const unsigned room = uxTaskGetNumberOfTasks() + SPARE;
    system_meter_t *out = calloc(1, sizeof *out);
    TaskStatus_t *task = malloc(room * sizeof *task);
    uint32_t us = 0;
    const int64_t start = esp_timer_get_time();
    const unsigned count = out && task ? uxTaskGetSystemState(task, room, &us) : 0;
    const int64_t took = esp_timer_get_time() - start;
    if (!count) {
        free(task);
        free(out);
        return NULL;
    }
    if (took > longest) {
        longest = took;
        ESP_LOGI(TAG, "reading %u tasks took %d us", count, (int)took);
    }
    qsort(task, count, sizeof *task, by_stack);
    take(out, task, count, us);
    remember(task, count, us);
    free(task);
    out->temperature = read_temperature();
    out->internal = read_memory(MALLOC_CAP_INTERNAL);
    out->external = read_memory(MALLOC_CAP_SPIRAM);
    return out;
}

const char *system_meter_ioctl_reset(void)
{
    switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power_on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC:
    case ESP_RST_CPU_LOCKUP: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT:
    case ESP_RST_PWR_GLITCH: return "brownout";
    case ESP_RST_USB: return "usb";
    default: return "other";
    }
}
