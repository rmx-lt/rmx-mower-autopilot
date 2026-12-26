#include <math.h>
#include <string.h>
#include "encoder_driver.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "geometry.h"
#include "motion.h"
#include "motion_duty.h"
#include "motion_start.h"
#include "motor_bus_close.h"
#include "motor_guard.h"
#include "motor_output_driver.h"
#include "motor_output_driver_close.h"
#include "shaft_motion.h"
#include "storage_settings.h"
#include "wheel_control.h"

#define COMMAND_LIFE_US 500000
#define REOPEN_US 500000
#define READ_TRIES 5 /* failed rounds in a row before the bus counts as failed */
#define CORE 1

static const char *TAG = "motion";

typedef enum { STOP, DUTY, DRIVE } motion_mode_t;

typedef struct {
    motion_mode_t mode;
    float a, b, blade; /* duty: left, right, blade. drive: m/s, rad/s, turns per second */
    int64_t time_us;
    bool clear_fault;
} command_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* s_command and s_shared */
static command_t s_command;
static motion_status_t s_shared;
static TaskHandle_t s_task;

/* Only the motion task uses these. */
static motion_status_t s_now;
static shaft_motion_t s_shaft[MOTION_SHAFTS];
static float s_integral[MOTION_SHAFTS];
static float s_blocked[MOTION_SHAFTS];
static int s_failed_reads;
static int64_t s_opened_us;

static void halt(void)
{
    memset(s_now.duty, 0, sizeof s_now.duty);
    memset(s_now.target, 0, sizeof s_now.target);
    memset(s_integral, 0, sizeof s_integral);
    memset(s_blocked, 0, sizeof s_blocked);
}

static void bus_failed(bool running)
{
    motor_output_driver_close();
    motor_bus_close();
    halt();
    s_now.bus_ready = false;
    if (running && s_now.fault == MOTION_OK) s_now.fault = MOTION_BUS_FAILED;
    ESP_LOGE(TAG, "I2C failed, motors off");
}

static void open_bus(int64_t now)
{
    if (s_opened_us && now - s_opened_us < REOPEN_US) return;
    s_opened_us = now;
    esp_err_t err = motor_output_driver_open();
    if (err == ESP_OK) err = encoder_driver_open();
    if (err != ESP_OK) {
        motor_output_driver_close();
        motor_bus_close();
        ESP_LOGW(TAG, "motor side does not answer: %s", esp_err_to_name(err));
        return;
    }
    for (int i = 0; i < MOTION_SHAFTS; i++) shaft_motion_reset(&s_shaft[i]);
    s_failed_reads = 0;
    s_now.bus_ready = true;
    ESP_LOGI(TAG, "motor side ready");
}

static bool read_shafts(void)
{
    shaft_motion_reading_t pair[MOTION_SHAFTS][2];
    bool failed[MOTION_SHAFTS] = {false}, all = true;
    for (int n = 0; n < 2; n++) {
        for (int i = 0; i < MOTION_SHAFTS; i++) {
            if (failed[i]) continue;
            failed[i] = encoder_driver_read(i, &pair[i][n].angle) != ESP_OK;
            pair[i][n].time_us = esp_timer_get_time();
        }
    }
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        if (failed[i]) {
            s_now.read_errors++;
            all = false;
        } else {
            shaft_motion_update(&s_shaft[i], pair[i]);
        }
        s_now.speed[i] = s_shaft[i].speed;
        s_now.turns[i] = s_shaft[i].turns;
    }
    s_failed_reads = all ? 0 : s_failed_reads + 1;
    return s_failed_reads < READ_TRIES;
}

static float full_speed(int shaft, float direction)
{
    static const storage_setting_t forward[] = {SETTING_FULL_LEFT, SETTING_FULL_RIGHT, SETTING_FULL_BLADE};
    static const storage_setting_t backward[] = {SETTING_BACK_LEFT, SETTING_BACK_RIGHT, SETTING_FULL_BLADE};
    return storage_settings_get(direction < 0 ? backward[shaft] : forward[shaft]);
}

static wheel_control_gains_t gains(int shaft, float direction)
{
    static const storage_setting_t deadband[] = {SETTING_DEADBAND_LEFT, SETTING_DEADBAND_RIGHT, SETTING_DEADBAND_BLADE};
    const bool blade = shaft == MOTION_BLADE;
    return (wheel_control_gains_t){
        .full_speed = full_speed(shaft, direction),
        .deadband = storage_settings_get(deadband[shaft]),
        .kp = storage_settings_get(blade ? SETTING_BLADE_KP : SETTING_KP),
        .ki = storage_settings_get(blade ? SETTING_BLADE_KI : SETTING_KI),
    };
}

static void follow(const command_t *command, const wheel_control_size_t *size, float dt)
{
    float wanted[MOTION_SHAFTS] = {command->a, command->b, command->blade};
    if (command->mode == DRIVE) wheel_control_mix(size, command->a, command->b, &wanted[0], &wanted[1]);
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        const float step = storage_settings_get(i == MOTION_BLADE ? SETTING_BLADE_RAMP : SETTING_WHEEL_RAMP) * dt;
        if (command->mode == DUTY) {
            s_now.target[i] = 0;
            s_integral[i] = 0;
            s_now.duty[i] = motor_guard_ramp(s_now.duty[i], wanted[i], step);
            continue;
        }
        const float full = full_speed(i, wanted[i]);
        const float limited = fminf(fmaxf(wanted[i], -full), full);
        s_now.target[i] = motor_guard_ramp(s_now.target[i], limited, step * full / 100);
        const wheel_control_gains_t g = gains(i, s_now.target[i]);
        const float before = s_integral[i];
        const float duty = wheel_control_step(&g, &s_integral[i], s_now.target[i], s_now.speed[i], dt);
        if (i != MOTION_BLADE || s_now.target[i] == 0) {
            s_now.duty[i] = duty;
            continue;
        }
        /* The heavy blade is far behind its target while it speeds up. The ramp also holds for the duty, or it starts hard. */
        s_now.duty[i] = motor_guard_ramp(s_now.duty[i], duty, step);
        if ((duty - s_now.duty[i]) * (s_now.target[i] - s_now.speed[i]) > 0) s_integral[i] = before;
    }
}

static void check_stall(float dt)
{
    static const motion_fault_t fault[MOTION_SHAFTS] = {MOTION_MOTOR_STALL_LEFT, MOTION_MOTOR_STALL_RIGHT, MOTION_BLADE_STALL};
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        if (!motor_guard_stalled(&s_blocked[i], s_now.duty[i], s_now.speed[i], dt, storage_settings_get(SETTING_STALL_DUTY),
                                 storage_settings_get(SETTING_STALL_TIME))) continue;
        s_now.fault = fault[i];
        halt();
        ESP_LOGE(TAG, "shaft %d gets power but does not turn, motors off", i);
        return;
    }
}

static command_t take_command(int64_t now)
{
    portENTER_CRITICAL(&s_lock);
    const command_t command = s_command;
    s_command.clear_fault = false;
    if (command.mode != STOP && now - command.time_us > COMMAND_LIFE_US) s_command.mode = STOP;
    const bool stop = s_command.mode == STOP;
    portEXIT_CRITICAL(&s_lock);
    command_t out = command;
    if (stop) out.mode = STOP;
    return out;
}

static void cycle(int64_t now, float dt)
{
    const wheel_control_size_t size = {
        .wheel_diameter = geometry_get()->wheel_diameter,
        .track_width = geometry_get()->track_width,
        .wheel_ratio = storage_settings_get(SETTING_WHEEL_RATIO),
    };
    float per_m, unused;
    wheel_control_mix(&size, 1, 0, &per_m, &unused);
    const float forward = fminf(full_speed(MOTION_LEFT, 1), full_speed(MOTION_RIGHT, 1));
    const float backward = fminf(full_speed(MOTION_LEFT, -1), full_speed(MOTION_RIGHT, -1));
    s_now.top_speed = fminf(forward, backward) / per_m; /* reached in both directions */
    s_now.top_turn_rate = 2 * s_now.top_speed / size.track_width;

    const command_t command = take_command(now);
    if (command.clear_fault) {
        s_now.cycle_max_ms = s_now.round_max_ms = 0;
        /* After a fault, set the motor side up again: a PWM board that lost its power looks like a stall. */
        if (s_now.fault != MOTION_OK) s_now.bus_ready = false;
        s_now.fault = MOTION_OK;
    }
    const bool running = command.mode != STOP && s_now.fault == MOTION_OK;
    if (!s_now.bus_ready) {
        halt();
        open_bus(now);
        return;
    }
    if (!read_shafts()) {
        bus_failed(running);
        return;
    }
    const bool was_on = s_now.duty[0] != 0 || s_now.duty[1] != 0 || s_now.duty[2] != 0;
    if (running) {
        follow(&command, &size, dt);
        check_stall(dt);
    } else {
        halt();
    }
    const bool on = s_now.duty[0] != 0 || s_now.duty[1] != 0 || s_now.duty[2] != 0;
    if ((on || was_on) && motor_output_driver_write(s_now.duty) != ESP_OK) bus_failed(running);
}

static void run(void *arg)
{
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    TickType_t wake = xTaskGetTickCount();
    int64_t last = esp_timer_get_time();
    for (;;) {
        const int64_t now = esp_timer_get_time();
        const float dt = (now - last) * 1e-6f;
        last = now;
        s_now.cycle_max_ms = fmaxf(s_now.cycle_max_ms, dt * 1000);
        cycle(now, dt);
        s_now.round_max_ms = fmaxf(s_now.round_max_ms, (esp_timer_get_time() - now) * 1e-3f);
        portENTER_CRITICAL(&s_lock);
        s_shared = s_now;
        portEXIT_CRITICAL(&s_lock);
        esp_task_wdt_reset();
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS((int)(1000 / storage_settings_get(SETTING_ROUNDS_PER_S))))) {
            vTaskDelay(1); /* late: still give the idle task its time */
            wake = xTaskGetTickCount();
        }
    }
}

esp_err_t motion_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = storage_settings_init();
    if (err == ESP_OK) err = geometry_init();
    if (err != ESP_OK) return err;
    return xTaskCreatePinnedToCore(run, "motion", stack_size, NULL, priority, &s_task, CORE) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t motion_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

esp_err_t motion_duty_init(void) { return motion_init(); }

static void command(motion_mode_t mode, float a, float b, float blade)
{
    const int64_t now = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    s_command = (command_t){mode, a, b, blade, now, s_command.clear_fault || mode == STOP};
    portEXIT_CRITICAL(&s_lock);
}

static float percent(float v) { return fminf(fmaxf(v, -100), 100); }

void motion_duty_set(float left, float right, float blade) { command(DUTY, percent(left), percent(right), percent(blade)); }

void motion_drive(float forward_m_s, float turn_rad_s, float blade_rpm) { command(DRIVE, forward_m_s, turn_rad_s, blade_rpm / 60); }

void motion_stop(void) { command(STOP, 0, 0, 0); }

void motion_read(motion_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_shared;
    portEXIT_CRITICAL(&s_lock);
}
