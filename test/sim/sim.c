#include "sim.h"
#include "sim_gnss.h"
#include "sim_gateway.h"
#include "sim_firmware.h"
#include "../check.h"
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "bootloader_random.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/uart.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_ota_ops.h"
#include "driver/temperature_sensor.h"
#include "esp_heap_caps.h"
#include "esp_core_dump.h"
#include "esp_partition.h"
#include "esp_hosted.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "lwip/netif.h"
#include "esp_system.h"
#include "esp_tls.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "lwip/sockets.h"
#include "sim_caster.h"
#include "lwip/udp.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "psa/crypto.h"

sim_shaft_t sim_shaft[3] = {{.full = 108, .deadband = 5, .inertia = 1}, {.full = 125, .deadband = 8, .inertia = 1}, {.full = 55, .deadband = 3, .inertia = 4}};
double sim_battery_volts = 12.75;
bool sim_bus_broken, sim_pwm_lost_power, sim_button, sim_sda_stuck;
bool sim_hub_lost_power, sim_no_contact[3];
double sim_hang_s;
int sim_refused_writes, sim_late_messages, sim_clocks_while_on;
int sim_disturbed_writes, sim_failed_reads, sim_bus_speed, sim_saves_while_moving;
int64_t sim_read_us[3][3];
int sim_driver_us = 50;

static int64_t s_us;
static int s_output_enable = 1;

/* ---- motors */

static uint8_t s_pwm[256] = {[0] = 0x11};
static const int s_forward[3] = {1, 0, 4}, s_backward[3] = {3, 2, 5};

static double channel_duty(int channel)
{
    const uint8_t *c = &s_pwm[6 + 4 * channel];
    if ((s_pwm[0] & 0x10) || s_output_enable || (c[3] & 0x10)) return 0;
    if (c[1] & 0x10) return 100;
    return ((c[2] | (c[3] & 0x0F) << 8) - (c[0] | (c[1] & 0x0F) << 8)) / 40.96;
}

double sim_power(int i) { return channel_duty(s_forward[i]) - channel_duty(s_backward[i]); }

static void physics(double dt)
{
    for (int i = 0; i < 3; i++) {
        sim_shaft_t *m = &sim_shaft[i];
        const double power = sim_power(i), above = fmax(0, fabs(power) - m->deadband) / (100 - m->deadband);
        const double wanted = copysign(fmax(0, above * m->full - m->load), power);
        const double time = m->inertia * (power == 0 ? 0.08 : 0.15);
        m->speed = m->blocked ? 0 : m->keeps && power == 0 ? m->speed : m->speed + (wanted - m->speed) * dt / time;
        m->turns += m->speed * dt;
    }
}

/* ---- timers and tasks: one thread runs at a time, the one that holds the turn */

struct sim_timer { esp_timer_create_args_t args; int64_t at; } s_timer[4];
static int s_timers;

static struct { const char *name; void (*run)(void *); void *arg; unsigned priority; int64_t wake; pthread_t thread; } s_task[20];
static int s_gateway_reader = -1; /* the task that waits for a byte of the gateway board */
static int s_tasks, s_turn = -1; /* -1: the test itself */
static __thread int s_me = -1;
static pthread_mutex_t s_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t s_changed = PTHREAD_COND_INITIALIZER;

static void wait_turn(void)
{
    while (s_turn != s_me) pthread_cond_wait(&s_changed, &s_mutex);
    pthread_mutex_unlock(&s_mutex);
}

static void give(int to)
{
    pthread_mutex_lock(&s_mutex);
    s_turn = to;
    pthread_cond_broadcast(&s_changed);
    wait_turn();
}

static void *thread_main(void *arg)
{
    s_me = (int)(intptr_t)arg;
    pthread_mutex_lock(&s_mutex);
    wait_turn();
    s_task[s_me].run(s_task[s_me].arg);
    return NULL;
}

int xTaskCreatePinnedToCore(void (*run)(void *), const char *name, uint32_t stack, void *arg, unsigned priority, TaskHandle_t *out, int core)
{
    int i = 0;
    while (i < s_tasks && s_task[i].run) i++;
    CHECK(i < 20);
    if (i == s_tasks) s_tasks++;
    s_task[i].name = name;
    s_task[i].run = run;
    s_task[i].arg = arg;
    s_task[i].priority = priority;
    s_task[i].wake = s_us;
    pthread_create(&s_task[i].thread, NULL, thread_main, (void *)(intptr_t)i);
    *out = &s_task[i];
    return pdPASS;
}

void vTaskDelete(TaskHandle_t task)
{
    CHECK(!task);
    pthread_detach(pthread_self());
    pthread_mutex_lock(&s_mutex);
    s_task[s_me].run = NULL;
    s_task[s_me].wake = INT64_MAX;
    s_turn = -1;
    pthread_cond_broadcast(&s_changed);
    pthread_mutex_unlock(&s_mutex);
    pthread_exit(NULL);
}

int sim_running(const char *task)
{
    int count = 0;
    for (int i = 0; i < s_tasks; i++) count += s_task[i].run && strcmp(s_task[i].name, task) == 0;
    return count;
}

/* Forty tasks: the ones of ESP-IDF fill up the list. The first two are the idle tasks, busy for 12 % and 30 %. */
int sim_measurements;
unsigned uxTaskGetNumberOfTasks(void) { return 40; }
TaskHandle_t xTaskGetIdleTaskHandleForCore(int core) { return (void *)(intptr_t)(core + 1); }
unsigned uxTaskGetSystemState(TaskStatus_t *out, unsigned room, uint32_t *us)
{
    if (room < 40) return 0;
    sim_measurements++;
    *us = s_us;
    for (int i = 0; i < 40; i++) {
        static const char *const idle[] = {"IDLE0", "IDLE1"};
        const char *name = i < 2 ? idle[i] : i - 2 < s_tasks ? s_task[i - 2].name : "sixteen letters"; /* 15 is the most */
        out[i] = (TaskStatus_t){.xHandle = (void *)(intptr_t)(i + 1), .pcTaskName = name, .xTaskNumber = i + 1, .uxBasePriority = i ? 10 : 0,
                                .ulRunTimeCounter = i == 0 ? s_us * 0.88 : i == 1 ? s_us * 0.7 : s_us / 1000, .usStackHighWaterMark = 100000 - i,
                                .xCoreID = i < 2 ? i : 0x7FFFFFFF};
    }
    return 40;
}

TickType_t xTaskGetTickCount(void) { return s_us / 1000; }

void sim_run(double seconds);
void vTaskDelay(TickType_t ticks)
{
    if (s_me < 0) { /* app_main or the test itself waits */
        sim_run(ticks / 1000.0);
        return;
    }
    s_task[s_me].wake = (s_us / 1000 + ticks) * 1000;
    give(-1);
}

int xTaskDelayUntil(TickType_t *wake, TickType_t period)
{
    *wake += period;
    if (*wake <= xTaskGetTickCount()) return 0;
    vTaskDelay(*wake - xTaskGetTickCount());
    return 1;
}

static void server_turn(void);

void sim_run(double seconds)
{
    const int64_t end = s_us + (int64_t)(seconds * 1e6);
    while (s_us < end) {
        for (;;) {
            int next = -1;
            for (int i = 0; i < s_tasks; i++) {
                if (s_task[i].wake <= s_us && (next < 0 || s_task[i].priority > s_task[next].priority)) next = i;
            }
            if (next < 0) break;
            give(next);
        }
        int64_t next = (s_us / 1000 + 1) * 1000;
        for (int i = 0; i < s_tasks; i++) if (s_task[i].wake < next) next = s_task[i].wake;
        physics((next - s_us) * 1e-6);
        s_us = next;
        if (s_us % 1000 == 0) {
            server_turn();
            sim_gateway_step();
            if (s_gateway_reader >= 0 && sim_gateway_waiting()) s_task[s_gateway_reader].wake = s_us;
        }
        for (int i = 0; i < s_timers; i++) {
            if (!s_timer[i].at || s_timer[i].at > s_us) continue;
            s_timer[i].at = 0;
            s_timer[i].args.callback(s_timer[i].args.arg);
        }
    }
}

void app_main(void);
void sim_boot(void)
{
    if (psa_crypto_init() != PSA_SUCCESS) abort();
    app_main();
}
void (*sim_time_asked)(void);
int64_t esp_timer_get_time(void)
{
    void (*asked)(void) = sim_time_asked;
    sim_time_asked = NULL;
    if (asked) asked();
    return s_us + 1;
}

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
    s_timer[s_timers].args = *args;
    *out = &s_timer[s_timers++];
    return ESP_OK;
}
esp_err_t esp_timer_start_once(esp_timer_handle_t timer, uint64_t us)
{
    if (timer->at) return ESP_ERR_INVALID_STATE;
    timer->at = s_us + us;
    return ESP_OK;
}
esp_err_t esp_timer_stop(esp_timer_handle_t timer)
{
    const bool on = timer->at;
    timer->at = 0;
    return on ? ESP_OK : ESP_ERR_INVALID_STATE;
}

/* ---- console */

static char s_out[1 << 20], s_in[16384];
static size_t s_out_size, s_in_at;

int sim_vprintf(const char *format, va_list args)
{
    const int n = vsnprintf(s_out + s_out_size, sizeof s_out - s_out_size, format, args);
    if (s_out_size + n < sizeof s_out) s_out_size += n;
    return n;
}
int sim_printf(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = sim_vprintf(format, args);
    va_end(args);
    return n;
}
static vprintf_like_t s_log_print = sim_vprintf;
vprintf_like_t esp_log_set_vprintf(vprintf_like_t function)
{
    const vprintf_like_t old = s_log_print;
    s_log_print = function;
    return old;
}
unsigned long sim_log_time(void) { return s_us / 1000; }
void sim_log(const char *tag, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    s_log_print(format, args);
    va_end(args);
}
size_t sim_strlcpy(char *to, const char *from, size_t size) { return snprintf(to, size, "%s", from); }
const char *sim_output(void) { return s_out; }
static char s_link_out[1 << 20];
static size_t s_link_out_size;
void sim_clear(void) { s_out_size = s_link_out_size = 0; s_out[0] = s_link_out[0] = 0; }
void sim_type(const char *line) { snprintf(s_in, sizeof s_in, "%s\r\n", line); s_in_at = 0; }
bool uart_is_driver_installed(int port) { return false; }
static bool s_uart_installed[3];
esp_err_t uart_driver_install(int port, int rx, int tx, int queue, void *handle, int flags)
{
    s_uart_installed[port] = true;
    return ESP_OK;
}
esp_err_t uart_param_config(int port, const uart_config_t *config) { return ESP_OK; }
esp_err_t uart_set_pin(int port, int tx, int rx, int rts, int cts)
{
    if (!s_uart_installed[port]) return ESP_FAIL; /* on the board, a byte before the driver can overflow the FIFO for good */
    if (port == UART_NUM_2 && tx == 5 && rx == 4) sim_gnss_take("\xFF", 1); /* the real pin sends a stray byte here */
    return ESP_OK;
}
int uart_write_bytes(int port, const void *data, size_t size)
{
    if (port == UART_NUM_1) sim_gateway_take(data, size);
    if (port == UART_NUM_2) sim_gnss_take(data, size);
    return size;
}
int uart_read_bytes(int port, void *out, uint32_t size, uint32_t ticks)
{
    if (port == UART_NUM_2) {
        const size_t got = sim_gnss_give(out, size, s_us);
        if (got || !ticks) return got;
        vTaskDelay(ticks);
        return sim_gnss_give(out, size, s_us);
    }
    if (port == UART_NUM_1) {
        size_t got = sim_gateway_give(out, size);
        if (got || !ticks) return got;
        s_gateway_reader = s_me;
        vTaskDelay(ticks);
        s_gateway_reader = -1;
        return sim_gateway_give(out, size);
    }
    if (!s_in[s_in_at]) return 0;
    *(char *)out = s_in[s_in_at++];
    return 1;
}

/* ---- pins */

esp_err_t gpio_config(const gpio_config_t *config) { return ESP_OK; }
esp_err_t gpio_set_level(int pin, uint32_t level)
{
    static uint32_t clock = 1;
    static int pulses;
    if (pin == 3) s_output_enable = level;
    if (pin == 2) {
        if (level && !clock && !s_output_enable) sim_clocks_while_on++;
        if (level && !clock && ++pulses % 9 == 0) sim_sda_stuck = false;
        clock = level;
    }
    return ESP_OK;
}
int gpio_get_level(int pin) { return pin == 35 ? !sim_button : pin == 1 ? !sim_sda_stuck : pin == 2; }

/* ---- I2C: the hub, the PWM board on channel 1, the encoders on 6 (left), 7 (right) and 5 (blade) */

struct sim_bus { int unused; } s_bus;
struct sim_device { uint8_t address; uint32_t speed; } s_device[16];
static int s_devices;
static uint8_t s_hub;
static bool s_clocks_first; /* the driver frees the bus before its next message */

esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t *config, i2c_master_bus_handle_t *out)
{
    if (config->sda_io_num != 1 || config->scl_io_num != 2) return ESP_FAIL;
    s_devices = 0;
    s_clocks_first = false;
    *out = &s_bus;
    return ESP_OK;
}
esp_err_t i2c_del_master_bus(i2c_master_bus_handle_t bus)
{
    if (s_devices) abort(); /* ESP-IDF refuses this, and the bus would never open again */
    return ESP_OK;
}
esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t bus, const i2c_device_config_t *config, i2c_master_dev_handle_t *out)
{
    static int next;
    sim_bus_speed = config->scl_speed_hz;
    *out = &s_device[next = (next + 1) % 16];
    (*out)->address = config->device_address;
    (*out)->speed = config->scl_speed_hz;
    s_devices++;
    return ESP_OK;
}
esp_err_t i2c_master_bus_rm_device(i2c_master_dev_handle_t device) { s_devices--; return ESP_OK; }

/* False: the message failed. */
static bool transfer(i2c_master_dev_handle_t device, size_t bytes, int conditions, int timeout_ms)
{
    CHECK(s_me >= 0);
    if (s_clocks_first || sim_sda_stuck) for (int i = 0; i < 18; i++) gpio_set_level(2, i % 2);
    if (sim_bus_broken) bytes = 1; /* nobody answers to the address */
    const bool late = sim_sda_stuck || sim_late_messages > 0;
    if (sim_late_messages > 0) sim_late_messages--;
    s_clocks_first = late;
    const int64_t bits = 9 * bytes + conditions;
    s_task[s_me].wake = s_us + (late ? timeout_ms * 1000 : bits * 1000000 / device->speed + sim_driver_us) + (int64_t)(sim_hang_s * 1e6);
    sim_hang_s = 0;
    give(-1);
    if (!sim_hub_lost_power) return !sim_bus_broken && !late;
    sim_hub_lost_power = false;
    s_hub = 0;
    return false;
}

static void power_loss(void)
{
    if (!sim_pwm_lost_power) return;
    memset(s_pwm, 0, sizeof s_pwm);
    s_pwm[0] = 0x11;
    for (int i = 0; i < 16; i++) s_pwm[6 + 4 * i + 3] = 0x10;
    sim_pwm_lost_power = false;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t device, const uint8_t *data, size_t size, int timeout_ms)
{
    const bool refused = device->address == 0x40 && sim_refused_writes > 0;
    if (refused) sim_refused_writes--;
    const bool sent = transfer(device, refused ? 1 : 1 + size, 2, timeout_ms); /* start, stop */
    power_loss();
    if (!sent || refused) return ESP_ERR_INVALID_RESPONSE;
    if (device->address == 0x70 && size == 1) {
        s_hub = data[0];
        return ESP_OK;
    }
    if (device->address != 0x40 || s_hub != 1 << 1) return ESP_ERR_INVALID_RESPONSE;
    if (sim_disturbed_writes > 0) {
        sim_disturbed_writes--;
        return ESP_ERR_INVALID_RESPONSE;
    }
    if (data[0] == 0xFE && !(s_pwm[0] & 0x10)) return ESP_OK; /* PRESCALE is blocked while awake */
    if (data[0] == 0xFD) for (int i = 0; i < 16; i++) s_pwm[6 + 4 * i + 3] = data[1];
    const bool increment = s_pwm[0] & 0x20;
    for (size_t i = 1; i < size; i++) s_pwm[(data[0] + (increment ? i - 1 : 0)) & 0xFF] = data[i];
    return ESP_OK;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t device, const uint8_t *data, size_t size, uint8_t *out, size_t out_size, int timeout_ms)
{
    if (!transfer(device, 1 + size + 1 + out_size, 3, timeout_ms)) return ESP_ERR_INVALID_RESPONSE; /* start, start again, stop */
    if (device->address == 0x40 && s_hub == 1 << 1) {
        memcpy(out, &s_pwm[data[0]], out_size);
        return ESP_OK;
    }
    if (device->address != 0x36 || data[0] != 0x0C || out_size != 2) return ESP_FAIL;
    const int shaft = s_hub == 1 << 6 ? 0 : s_hub == 1 << 7 ? 1 : s_hub == 1 << 5 ? 2 : -1;
    if (shaft < 0 || sim_no_contact[shaft]) return ESP_ERR_INVALID_RESPONSE;
    if (sim_failed_reads > 0) {
        sim_failed_reads--;
        return ESP_ERR_INVALID_RESPONSE;
    }
    memmove(sim_read_us[shaft], &sim_read_us[shaft][1], 2 * sizeof(int64_t));
    sim_read_us[shaft][2] = s_us;
    const int raw = (int64_t)floor((shaft ? -1 : 1) * sim_shaft[shaft].turns * 4096 + 1000) & 4095;
    out[0] = raw >> 8;
    out[1] = raw & 0xFF;
    return ESP_OK;
}

esp_err_t i2c_master_probe(i2c_master_bus_handle_t bus, uint16_t address, int timeout_ms)
{
    struct sim_device device = {address, 100000};
    if (!transfer(&device, 1, 2, timeout_ms)) return sim_bus_broken ? ESP_ERR_NOT_FOUND : ESP_ERR_TIMEOUT;
    return address == 0x40 && s_hub == 1 << 1 ? ESP_OK : ESP_ERR_NOT_FOUND;
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t device, uint8_t *out, size_t size, int timeout_ms)
{
    if (!transfer(device, 1 + size, 2, timeout_ms) || device->address != 0x70 || size != 1) return ESP_ERR_INVALID_RESPONSE;
    power_loss();
    *out = s_hub;
    if (s_hub == 1 << 1 && s_pwm[0] & 1) *out &= s_pwm[0]; /* ALLCALL: both pull the same wire low */
    return ESP_OK;
}

/* ---- battery */

struct sim_adc { int unused; } s_adc;
struct sim_cali { int unused; } s_cali;
static bool s_adc_used, s_random;
/* The random numbers of the chip take the ADC: both at once give wrong values. */
void bootloader_random_enable(void)
{
    if (s_adc_used) abort();
    s_random = true;
}
void bootloader_random_disable(void) { s_random = false; }
esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *c, adc_oneshot_unit_handle_t *out)
{
    if (s_random) abort();
    s_adc_used = true;
    *out = &s_adc;
    return ESP_OK;
}
esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t u, int channel, const adc_oneshot_chan_cfg_t *c) { return ESP_OK; }
esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t u, int channel, int *raw)
{
    double load = 0;
    for (int i = 0; i < 3; i++) load += fabs(sim_power(i)) / 100;
    *raw = lround((sim_battery_volts - 0.5 * load) / 5 * 1000);
    return ESP_OK;
}
esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *c, adc_cali_handle_t *out) { *out = &s_cali; return ESP_OK; }
esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t h, int raw, int *mv) { *mv = raw; return ESP_OK; }

/* ---- flash */

static struct { char key[16]; uint32_t value; char text[64]; } s_nvs[40];
static uint8_t s_log[1 << 20];
uint8_t sim_report[1 << 18];
static const esp_partition_t s_partition = {sizeof s_log, "test_log"}, s_report = {sizeof sim_report, "coredump"};

void sim_saving(void)
{
    for (int i = 0; i < 3; i++) if (sim_power(i) != 0) sim_saves_while_moving++;
}
const char *esp_err_to_name(esp_err_t err) { static char text[16]; snprintf(text, sizeof text, "0x%x", err); return text; }
#define NVS 1
#define NVS_IDENTITY 2
esp_err_t nvs_flash_init_partition(const char *partition) { return ESP_OK; }
esp_err_t nvs_flash_erase_partition(const char *partition) { return ESP_OK; }
esp_err_t nvs_open_from_partition(const char *partition, const char *space, int mode, nvs_handle_t *out)
{
    *out = strcmp(partition, "identity") == 0 ? NVS_IDENTITY : NVS;
    return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t nvs) { sim_saving(); return ESP_OK; }
esp_err_t nvs_get_stats(const char *partition, nvs_stats_t *out)
{
    *out = strcmp(partition, "identity") == 0 ? (nvs_stats_t){360, 2016} : (nvs_stats_t){150, 756};
    return ESP_OK;
}
static int slot(const char *key)
{
    int i = 0;
    while (s_nvs[i].key[0] && strcmp(s_nvs[i].key, key) != 0) i++;
    return i;
}
esp_err_t nvs_get_u32(nvs_handle_t nvs, const char *key, uint32_t *out)
{
    const int i = slot(key);
    *out = s_nvs[i].value;
    return s_nvs[i].key[0] ? ESP_OK : ESP_ERR_NOT_FOUND;
}
esp_err_t nvs_set_u32(nvs_handle_t nvs, const char *key, uint32_t value)
{
    if (strlen(key) > 15) return ESP_ERR_INVALID_ARG;
    const int i = slot(key);
    strcpy(s_nvs[i].key, key);
    s_nvs[i].value = value;
    return ESP_OK;
}
esp_err_t nvs_get_str(nvs_handle_t nvs, const char *key, char *out, size_t *size)
{
    const int i = slot(key);
    if (!s_nvs[i].key[0]) return ESP_ERR_NVS_NOT_FOUND;
    if (strlen(s_nvs[i].text) >= *size) return ESP_ERR_INVALID_SIZE;
    strcpy(out, s_nvs[i].text);
    return ESP_OK;
}
esp_err_t nvs_set_str(nvs_handle_t nvs, const char *key, const char *value)
{
    const int i = slot(key);
    if (strlen(key) > 15 || strlen(value) >= sizeof s_nvs[i].text) return ESP_ERR_INVALID_ARG;
    strcpy(s_nvs[i].key, key);
    strcpy(s_nvs[i].text, value);
    return ESP_OK;
}
bool sim_flash_full;
void (*sim_crash)(const char *details);
void esp_system_abort(const char *details)
{
    CHECK(sim_crash && sim_power(0) == 0 && sim_power(1) == 0 && sim_power(2) == 0);
    sim_crash(details);
    abort();
}
int GPIO;
void __real_esp_panic_handler(void *info) {}
static struct { nvs_handle_t nvs; char key[16], data[16384]; size_t size; } s_blob[8];
static int find_blob(nvs_handle_t nvs, const char *key)
{
    for (int i = 0; i < 8; i++) if (s_blob[i].size && s_blob[i].nvs == nvs && strcmp(s_blob[i].key, key) == 0) return i;
    return -1;
}
esp_err_t nvs_get_blob(nvs_handle_t nvs, const char *key, void *out, size_t *size)
{
    const int i = find_blob(nvs, key);
    if (i < 0) return ESP_ERR_NVS_NOT_FOUND;
    if (out && *size < s_blob[i].size) return ESP_ERR_INVALID_SIZE;
    if (out) memcpy(out, s_blob[i].data, s_blob[i].size);
    *size = s_blob[i].size;
    return ESP_OK;
}
esp_err_t nvs_erase_key(nvs_handle_t nvs, const char *key)
{
    const int i = find_blob(nvs, key);
    if (i < 0) return ESP_ERR_NVS_NOT_FOUND;
    s_blob[i].size = 0;
    return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t nvs, const char *key, const void *value, size_t size)
{
    int i = find_blob(nvs, key);
    if (sim_flash_full || size > sizeof s_blob[0].data || strlen(key) > 15) return ESP_FAIL;
    for (int k = 0; i < 0; k++) if (!s_blob[k].size) i = k;
    s_blob[i].nvs = nvs;
    strcpy(s_blob[i].key, key);
    memcpy(s_blob[i].data, value, size);
    s_blob[i].size = size;
    return ESP_OK;
}
void sim_nvs_write(FILE *to) { fwrite(s_nvs, sizeof s_nvs, 1, to); fwrite(s_blob, sizeof s_blob, 1, to); }
bool sim_nvs_read(FILE *from) { return fread(s_nvs, sizeof s_nvs, 1, from) && fread(s_blob, sizeof s_blob, 1, from); }
void sim_store_old_certificate(const char *text) { nvs_set_blob(NVS, "certificate", text, strlen(text)); }
bool sim_has_old_certificate(void) { return find_blob(NVS, "certificate") >= 0; }
void sim_flash_file(const char *path, bool save)
{
    FILE *file = fopen(path, save ? "wb" : "rb");
    if (!file || (save ? fwrite(s_blob, sizeof s_blob, 1, file) : fread(s_blob, sizeof s_blob, 1, file)) != 1) abort();
    fclose(file);
}

#ifdef _WIN32
static __attribute__((section("kept$a"))) uint32_t s_kept_start[1] = {0};
static __attribute__((section("kept$z"))) uint32_t s_kept_end[1] = {0};
#else
extern uint32_t s_kept_start[] __asm__("__start_kept"), s_kept_end[] __asm__("__stop_kept");
#endif
void sim_memory_file(const char *path, bool save)
{
    FILE *file = fopen(path, save ? "wb" : "rb");
    uint32_t boot = 0;
    nvs_get_u32(NVS, "boot", &boot);
    if (!file || (save ? fwrite(&boot, sizeof boot, 1, file) : fread(&boot, sizeof boot, 1, file)) != 1) abort();
    nvs_set_u32(NVS, "boot", boot);
    uint32_t *volatile start = s_kept_start; /* two arrays for the compiler, and one memory */
    const size_t size = (char *)s_kept_end - (char *)start;
    CHECK(size > 1000);
    if ((save ? fwrite(start, 1, size, file) : fread(start, 1, size, file)) != size) abort();
    fclose(file);
}
const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label) { return subtype == ESP_PARTITION_SUBTYPE_DATA_COREDUMP ? &s_report : &s_partition; }
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t offset, size_t size)
{
    if (offset % 4096 || size % 4096 || offset + size > p->size) return ESP_ERR_INVALID_ARG;
    sim_saving();
    memset(s_log + offset, 0xFF, size);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t offset, const void *data, size_t size)
{
    if (offset + size > p->size) return ESP_ERR_INVALID_SIZE;
    for (size_t i = 0; i < size; i++) s_log[offset + i] &= ((const uint8_t *)data)[i];
    return ESP_OK;
}
esp_err_t esp_partition_read(const esp_partition_t *p, size_t offset, void *data, size_t size)
{
    if (offset + size > p->size) return ESP_ERR_INVALID_SIZE;
    memcpy(data, (p == &s_report ? sim_report : s_log) + offset, size);
    return ESP_OK;
}

static const char *s_reason;
static uint8_t add_report(size_t size)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < size; i++) sum += sim_report[i];
    return sum;
}
void sim_report_write(size_t size, const char *reason)
{
    s_reason = reason;
    for (size_t i = 0; i < size; i++) sim_report[i] = i * 7 + i / 251;
    const uint32_t stored = size;
    memcpy(sim_report, &stored, sizeof stored);
    sim_report[size - 1] = add_report(size - 1);
}
esp_err_t esp_core_dump_image_get(size_t *address, size_t *size)
{
    uint32_t stored;
    memcpy(&stored, sim_report, sizeof stored);
    if (stored == 0 || stored == UINT32_MAX) return ESP_ERR_NOT_FOUND; /* the first one is a flash without a report in the simulator */
    if (stored > sizeof sim_report) return ESP_ERR_INVALID_SIZE;
    *address = 0x900000;
    *size = stored;
    return ESP_OK;
}
esp_err_t esp_core_dump_image_check(void)
{
    size_t address, size;
    const esp_err_t err = esp_core_dump_image_get(&address, &size);
    return err != ESP_OK ? err : add_report(size - 1) == sim_report[size - 1] ? ESP_OK : ESP_ERR_INVALID_CRC;
}
esp_err_t esp_core_dump_image_erase(void)
{
    sim_saving();
    memset(sim_report, 0xFF, sizeof sim_report);
    return ESP_OK;
}
esp_err_t esp_core_dump_get_panic_reason(char *reason, size_t size)
{
    if (s_reason) snprintf(reason, size, "%s", s_reason);
    return s_reason ? ESP_OK : ESP_ERR_NOT_FOUND;
}
esp_err_t esp_core_dump_get_summary(esp_core_dump_summary_t *out)
{
    *out = (esp_core_dump_summary_t){.exc_task = "motion", .exc_pc = 0x4ff0abcd, .app_elf_sha256 = "14d02ee5a", .ex_info.mcause = 7};
    return ESP_OK;
}

/* ---- Wi-Fi */

char sim_wifi_name[33], sim_wifi_password[65];
bool sim_wifi_broken;
static wifi_config_t s_wifi;

esp_err_t esp_netif_init(void) { return ESP_OK; }
void *esp_netif_create_default_wifi_ap(void) { return &s_wifi; }
static int s_network_questions; /* the IP stack knows the network a little later */
bool esp_netif_is_netif_up(esp_netif_t *network) { return ++s_network_questions > 3; }
esp_err_t esp_netif_get_netif_impl_name(esp_netif_t *network, char *name)
{
    strcpy(name, s_network_questions > 3 ? "ap1" : "lo0");
    return ESP_OK;
}
struct netif *netif_find(const char *name) { static struct netif s_ap = {"ap1"}; return strcmp(name, "ap1") == 0 ? &s_ap : NULL; }
char sim_names_network[6], sim_link_network[6];
void udp_bind_netif(struct udp_pcb *pcb, const struct netif *network) { strcpy(sim_names_network, network->name); }
bool sim_router_offered = true;
esp_err_t esp_netif_dhcps_option(esp_netif_t *network, int mode, int option, void *value, uint32_t size)
{
    if (option == ESP_NETIF_ROUTER_SOLICITATION_ADDRESS) sim_router_offered = *(uint8_t *)value;
    return ESP_OK;
}
esp_err_t esp_event_loop_create_default(void) { return ESP_OK; }
static void (*s_wifi_event)(void *, esp_event_base_t, int32_t, void *);
esp_err_t esp_event_handler_register(esp_event_base_t base, int32_t id, void (*run)(void *, esp_event_base_t, int32_t, void *), void *arg)
{
    if (strcmp(base, WIFI_EVENT) == 0) s_wifi_event = run;
    return ESP_OK;
}
static int s_wifi_devices;
void sim_wifi_client(bool joins)
{
    s_wifi_devices += joins ? 1 : -1;
    s_wifi_event(NULL, WIFI_EVENT, joins ? WIFI_EVENT_AP_STACONNECTED : WIFI_EVENT_AP_STADISCONNECTED, NULL);
}
/* Device n has the signal -40 - n. esp_hosted 2.13.1 reads the answer without a look at it. */
bool sim_wifi_silent;
void *__wrap_rpc_slaveif_wifi_ap_get_sta_list(void *request);
void *__real_rpc_slaveif_wifi_ap_get_sta_list(void *request) { return sim_wifi_silent ? NULL : calloc(1, 400); }
esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *out)
{
    char *answer = __wrap_rpc_slaveif_wifi_ap_get_sta_list(NULL);
    if (answer[399]) abort();
    free(answer);
    out->num = sim_wifi_silent ? 0 : s_wifi_devices;
    for (int i = 0; i < out->num; i++) out->sta[i] = (wifi_sta_info_t){{i}, -40 - i};
    return sim_wifi_silent ? ESP_FAIL : ESP_OK;
}
/* Device n has the address 192.168.4.(2 + n). */
esp_err_t esp_netif_dhcps_get_clients_by_mac(esp_netif_t *network, int count, esp_netif_pair_mac_ip_t *pair)
{
    for (int i = 0; i < count; i++) pair[i].ip.addr = __builtin_bswap32(0xC0A80402 + pair[i].mac[0]);
    return ESP_OK;
}
/* The phone is always the second device. */
int sim_getpeername(int fd, struct sockaddr *out, socklen_t *size)
{
    const uint32_t mapped[4] = {0, 0, __builtin_bswap32(0xFFFF), __builtin_bswap32(0xC0A80403)};
    ((struct sockaddr_in6 *)out)->sin6_family = AF_INET6;
    memcpy(&((struct sockaddr_in6 *)out)->sin6_addr, mapped, sizeof mapped);
    return 0;
}
int esp_hosted_get_coprocessor_fwversion(esp_hosted_coprocessor_fwver_t *out)
{
    *out = (esp_hosted_coprocessor_fwver_t){2, 13, 1};
    return ESP_OK;
}
esp_err_t esp_wifi_init(const wifi_init_config_t *config) { return sim_wifi_broken ? ESP_FAIL : ESP_OK; }
esp_err_t esp_wifi_set_storage(int storage) { return ESP_OK; }
esp_err_t esp_wifi_set_mode(int mode) { return ESP_OK; }
esp_err_t esp_wifi_set_config(int interface, wifi_config_t *config) { s_wifi = *config; return ESP_OK; }
esp_err_t esp_wifi_start(void)
{
    if (s_wifi.ap.authmode == WIFI_AUTH_OPEN) return ESP_FAIL;
    snprintf(sim_wifi_name, sizeof sim_wifi_name, "%s", (char *)s_wifi.ap.ssid);
    snprintf(sim_wifi_password, sizeof sim_wifi_password, "%s", (char *)s_wifi.ap.password);
    return ESP_OK;
}

/* ---- queues and mutexes: a task never waits in them here, because it never gives its turn away inside */

struct sim_queue { size_t size; unsigned length, count, first; char *data; };
QueueHandle_t xQueueCreate(unsigned length, size_t size)
{
    struct sim_queue *q = calloc(1, sizeof *q);
    *q = (struct sim_queue){size, length, 0, 0, malloc(length * size)};
    return q;
}
int xQueueSend(QueueHandle_t q, const void *item, TickType_t wait)
{
    if (q->count == q->length) return 0;
    memcpy(q->data + (q->first + q->count++) % q->length * q->size, item, q->size);
    return pdTRUE;
}
int xQueueReceive(QueueHandle_t q, void *item, TickType_t wait)
{
    if (!q->count) return 0;
    memcpy(item, q->data + q->first * q->size, q->size);
    q->first = (q->first + 1) % q->length;
    q->count--;
    return pdTRUE;
}
unsigned uxQueueMessagesWaiting(QueueHandle_t q) { return q->count; }

struct sim_stream { size_t size, count, first; char data[]; };
StreamBufferHandle_t xStreamBufferCreate(size_t size, size_t trigger)
{
    struct sim_stream *s = calloc(1, sizeof *s + size);
    s->size = size;
    return s;
}
size_t xStreamBufferSend(StreamBufferHandle_t s, const void *data, size_t size, TickType_t wait)
{
    size_t sent = 0;
    for (; sent < size && s->count < s->size; sent++) s->data[(s->first + s->count++) % s->size] = ((const char *)data)[sent];
    return sent;
}
size_t xStreamBufferReceive(StreamBufferHandle_t s, void *out, size_t size, TickType_t wait)
{
    for (; !s->count && wait; wait--) vTaskDelay(1);
    size_t got = 0;
    for (; got < size && s->count; got++, s->count--) {
        ((char *)out)[got] = s->data[s->first];
        s->first = (s->first + 1) % s->size;
    }
    return got;
}
int xStreamBufferReset(StreamBufferHandle_t s)
{
    s->count = 0;
    return pdPASS;
}

int sim_mutex_errors;
struct sim_mutex { bool taken; };
SemaphoreHandle_t xSemaphoreCreateMutex(void) { return calloc(1, sizeof(struct sim_mutex)); }
int xSemaphoreTake(SemaphoreHandle_t m, TickType_t wait) { sim_mutex_errors += m->taken; m->taken = true; return 1; }
int xSemaphoreGive(SemaphoreHandle_t m) { sim_mutex_errors += !m->taken; m->taken = false; return 1; }

/* ---- memory, DNS and encryption */

int sim_reset_reason = ESP_RST_POWERON;
esp_reset_reason_t esp_reset_reason(void) { return sim_reset_reason; }

esp_err_t temperature_sensor_install(const temperature_sensor_config_t *config, temperature_sensor_handle_t *out)
{
    *out = (void *)config;
    return ESP_OK;
}
esp_err_t temperature_sensor_uninstall(temperature_sensor_handle_t sensor) { return ESP_OK; }
esp_err_t temperature_sensor_enable(temperature_sensor_handle_t sensor) { return ESP_OK; }
esp_err_t temperature_sensor_get_celsius(temperature_sensor_handle_t sensor, float *out)
{
    *out = 48.54f;
    return ESP_OK;
}

/* As on the board: the firmware does not use the external memory. */
bool sim_no_buffers;
void *heap_caps_malloc(size_t size, uint32_t kind) { return sim_no_buffers ? NULL : malloc(size); }
size_t heap_caps_get_free_size(uint32_t kind) { return 10000; }
size_t heap_caps_get_total_size(uint32_t kind) { return kind & MALLOC_CAP_INTERNAL ? 440000 : 0; }
void heap_caps_get_info(multi_heap_info_t *out, uint32_t kind)
{
    *out = kind & MALLOC_CAP_INTERNAL ? (multi_heap_info_t){sim_free_memory, 114688, 60000} : (multi_heap_info_t){0};
}

uint32_t sim_free_memory = 200000;
uint32_t sim_lowest_memory = 200000;
bool sim_memory_counts;
sim_no_memory_t sim_no_memory;
static int s_used_memory;
uint32_t esp_get_free_heap_size(void) { return sim_free_memory - (sim_memory_counts ? s_used_memory : 0); }
void sim_use_memory(int bytes)
{
    s_used_memory += bytes;
    const uint32_t now = esp_get_free_heap_size();
    if (now < sim_lowest_memory) sim_lowest_memory = now;
}

static struct udp_pcb s_udp;
static udp_recv_fn s_udp_receive;
static struct pbuf s_answer;
struct udp_pcb *udp_new(void) { return &s_udp; }
int udp_bind(struct udp_pcb *pcb, const ip_addr_t *address, uint16_t port) { pcb->port = port; return 0; }
void udp_recv(struct udp_pcb *pcb, udp_recv_fn run, void *arg) { s_udp_receive = run; }
int udp_sendto(struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *to, uint16_t port) { s_answer = *p; return 0; }
struct pbuf *pbuf_alloc(int layer, size_t size, int type)
{
    struct pbuf *p = calloc(1, sizeof *p);
    p->tot_len = size;
    return p;
}
void pbuf_free(struct pbuf *p) { free(p); }
size_t pbuf_copy_partial(const struct pbuf *p, void *to, size_t size, size_t offset)
{
    memcpy(to, p->data, p->tot_len);
    return p->tot_len;
}
int pbuf_take(struct pbuf *p, const void *from, size_t size) { memcpy(p->data, from, size); return 0; }
size_t sim_ask_name(uint8_t *message, size_t size)
{
    if (s_udp.port != 53) return 0;
    struct pbuf *p = pbuf_alloc(0, size, 0);
    memcpy(p->data, message, size);
    s_answer.tot_len = 0;
    s_udp_receive(NULL, &s_udp, p, NULL, 5000);
    memcpy(message, s_answer.data, s_answer.tot_len);
    return s_answer.tot_len;
}

static bool s_sending; /* the server task stands still */
static void stand_still(double seconds)
{
    s_sending = true;
    sim_run(seconds);
    s_sending = false;
}

double sim_handshake_s;
static char s_certificate[8193];
const char *sim_link_certificate(void) { return s_certificate; }
esp_tls_t *esp_tls_init(void)
{
    if (sim_no_memory == SIM_NO_TLS) return NULL;
    sim_use_memory(35000);
    return calloc(1, sizeof(esp_tls_t));
}
esp_err_t esp_tls_server_session_init(esp_tls_cfg_server_t *config, int fd, esp_tls_t *tls)
{
    if (sim_no_memory == SIM_NO_TLS_SESSION) return ESP_ERR_NO_MEM;
    if (config->servercert_bytes != strlen((const char *)config->servercert_buf) + 1) return ESP_FAIL;
    snprintf(s_certificate, sizeof s_certificate, "%s", (const char *)config->servercert_buf);
    tls->start_us = s_us;
    return ESP_OK;
}
int esp_tls_server_session_continue_async(esp_tls_t *tls)
{
    if (sim_no_memory == SIM_NO_HANDSHAKE && s_us - tls->start_us >= 50000) return -1;
    return s_us - tls->start_us >= sim_handshake_s * 1e6 ? 0 : ESP_TLS_ERR_SSL_WANT_READ;
}
void esp_tls_server_session_delete(esp_tls_t *tls)
{
    sim_use_memory(-35000);
    free(tls);
}
ssize_t esp_tls_conn_read(esp_tls_t *tls, void *data, size_t size) { return -1; }
ssize_t esp_tls_conn_write(esp_tls_t *tls, const void *data, size_t size) { return -1; }
ssize_t esp_tls_get_bytes_avail(esp_tls_t *tls) { return 0; }
int sim_select(int count, sim_fd_set *read, sim_fd_set *write, sim_fd_set *except, struct timeval *wait)
{
    if (write && *write == SIM_CASTER_SOCKET) return sim_caster_select(wait->tv_sec);
    stand_still(0.01);
    return 1;
}

/* ---- web server with one WebSocket address */

#define SOCKETS 600
#define WORKS 6 /* CONFIG_LWIP_UDP_RECVMBOX_SIZE */
bool sim_client_alive = true, sim_send_blocks;
static httpd_config_t s_http;
static httpd_uri_t s_uri;
static bool s_open[SOCKETS], s_abort[SOCKETS];
int sim_kept_connections;
static int s_newest = 500; /* the socket of the client. The firmware really closes it, so it must not be one of this program */
static const char *s_origin;
static httpd_ws_frame_t s_incoming;
static struct { void (*work)(void *); void *arg; int close; } s_work[WORKS];
static int s_works;
static void *s_context[SOCKETS];
static void (*s_end_context)(void *);

int sim_setsockopt(int fd, int level, int name, const void *value, unsigned size)
{
    if (level == SOL_SOCKET && name == SO_LINGER) s_abort[fd] = ((const struct linger *)value)->l_onoff && !((const struct linger *)value)->l_linger;
    return 0;
}

static void close_fd(int fd)
{
    if (!s_open[fd]) return;
    s_open[fd] = false;
    if ((!sim_client_alive || sim_send_blocks) && !s_abort[fd]) sim_kept_connections++;
    s_http.close_fn(&s_http, fd);
    s_end_context(s_context[fd]);
}

static void deliver(httpd_ws_frame_t frame)
{
    httpd_req_t request = {s_newest};
    if (!s_open[s_newest]) return;
    s_incoming = frame;
    if (s_uri.handler(&request) != ESP_OK) close_fd(s_newest);
}

static void server_turn(void)
{
    for (int count = s_sending ? 0 : s_works; count > 0; count--) {
        const typeof(s_work[0]) next = s_work[0];
        memmove(s_work, s_work + 1, --s_works * sizeof *s_work);
        if (next.work) next.work(next.arg);
        else close_fd(next.close);
    }
}

/* The other server has the page on port 80. */
static httpd_config_t s_page_http;
static httpd_uri_t s_page_uri;
static int s_page_status;
static char s_page[4096];
char sim_page_network[6];

esp_err_t httpd_start(httpd_handle_t *out, const httpd_config_t *config)
{
    const bool page = config->server_port == 80;
    if (s_http.server_port && config->ctrl_port == s_http.ctrl_port) return ESP_FAIL;
    *(page ? &s_page_http : &s_http) = *config;
    strcpy(page ? sim_page_network : sim_link_network, config->if_name->ifr_name);
    *out = page ? &s_page_http : &s_http;
    return ESP_OK;
}
esp_err_t httpd_register_uri_handler(httpd_handle_t server, const httpd_uri_t *uri)
{
    httpd_uri_t *to = server == &s_page_http ? &s_page_uri : &s_uri;
    if (to->uri) abort(); /* each server has one address */
    *to = *uri;
    return ESP_OK;
}
esp_err_t httpd_resp_set_hdr(httpd_req_t *request, const char *name, const char *value) { return ESP_OK; }
esp_err_t httpd_resp_send(httpd_req_t *request, const char *text, ssize_t size)
{
    s_page_status = 200;
    snprintf(s_page, sizeof s_page, "%s", text);
    return ESP_OK;
}
int sim_page(int method, const char *path)
{
    s_page[0] = 0;
    if (!s_page_uri.uri || strcmp(path, s_page_uri.uri) != 0) return 404;
    if (method != s_page_uri.method) return 405;
    httpd_req_t request = {0};
    s_page_status = 500;
    s_page_uri.handler(&request);
    return s_page_status;
}
const char *sim_page_text(void) { return s_page; }
esp_err_t httpd_queue_work(httpd_handle_t server, void (*work)(void *), void *arg)
{
    if (s_works == WORKS) return ESP_FAIL;
    s_work[s_works].work = work;
    s_work[s_works++].arg = arg;
    return ESP_OK;
}
esp_err_t httpd_sess_trigger_close(httpd_handle_t server, int fd)
{
    if (s_works == WORKS) return ESP_FAIL;
    s_work[s_works].work = NULL;
    s_work[s_works++].close = fd;
    return ESP_OK;
}
int httpd_req_to_sockfd(httpd_req_t *request) { return request->fd; }
void *httpd_sess_get_transport_ctx(httpd_handle_t server, int fd) { return s_context[fd]; }
void httpd_sess_set_transport_ctx(httpd_handle_t server, int fd, void *context, void (*end)(void *))
{
    s_context[fd] = context;
    s_end_context = end;
}
esp_err_t httpd_sess_set_recv_override(httpd_handle_t server, int fd, httpd_recv_func_t run) { return ESP_OK; }
esp_err_t httpd_sess_set_send_override(httpd_handle_t server, int fd, httpd_send_func_t run) { return ESP_OK; }
esp_err_t httpd_sess_set_pending_override(httpd_handle_t server, int fd, httpd_pending_func_t run) { return ESP_OK; }
size_t httpd_req_get_hdr_value_len(httpd_req_t *request, const char *name) { return s_origin ? strlen(s_origin) : 0; }
esp_err_t httpd_req_get_hdr_value_str(httpd_req_t *request, const char *name, char *out, size_t size)
{
    snprintf(out, size, "%s", s_origin);
    return strlen(s_origin) < size ? ESP_OK : ESP_FAIL;
}
esp_err_t httpd_resp_send_err(httpd_req_t *request, int error, const char *text) { return ESP_OK; }
esp_err_t httpd_ws_recv_frame(httpd_req_t *request, httpd_ws_frame_t *frame, size_t size)
{
    uint8_t *to = frame->payload;
    if (size && size < s_incoming.len) return ESP_ERR_INVALID_SIZE;
    if (size) memcpy(to, s_incoming.payload, s_incoming.len);
    *frame = s_incoming;
    frame->payload = to;
    return ESP_OK;
}
esp_err_t httpd_ws_send_frame_async(httpd_handle_t server, int fd, httpd_ws_frame_t *frame)
{
    if (!s_open[fd]) return ESP_FAIL;
    if (sim_send_blocks) {
        stand_still(1);
        return ESP_FAIL;
    }
    if (frame->type == HTTPD_WS_TYPE_PING) {
        if (sim_client_alive) deliver((httpd_ws_frame_t){.final = true, .type = HTTPD_WS_TYPE_PONG});
        return ESP_OK;
    }
    char close_text[64];
    if (frame->type == HTTPD_WS_TYPE_CLOSE) {
        const int length = snprintf(close_text, sizeof close_text, "CLOSE %d %.*s", frame->payload[0] << 8 | frame->payload[1], (int)frame->len - 2, (char *)frame->payload + 2);
        *frame = (httpd_ws_frame_t){.payload = (uint8_t *)close_text, .len = length};
        if (sim_client_alive) httpd_sess_trigger_close(server, fd);
    }
    const int n = snprintf(s_link_out + s_link_out_size, sizeof s_link_out - s_link_out_size, "%.*s\n", (int)frame->len, (char *)frame->payload);
    if (s_link_out_size + n < sizeof s_link_out) s_link_out_size += n;
    return ESP_OK;
}

bool sim_link_open(const char *origin)
{
    httpd_req_t request = {s_newest + 1};
    s_origin = origin;
    if (s_http.server_port != 443 || s_http.open_fn(&s_http, s_newest + 1) != ESP_OK) return false;
    if (s_uri.ws_pre_handshake_cb(&request) != ESP_OK) return false;
    s_open[++s_newest] = true;
    return s_uri.ws_post_handshake_cb(&request) == ESP_OK;
}
void sim_link_send(const char *text)
{
    deliver((httpd_ws_frame_t){.final = true, .type = HTTPD_WS_TYPE_TEXT, .payload = (uint8_t *)text, .len = strlen(text)});
}
void sim_link_leave(void) { close_fd(s_newest); }
bool sim_link_is_open(void) { return s_open[s_newest]; }
const char *sim_link_output(void) { return s_link_out; }
