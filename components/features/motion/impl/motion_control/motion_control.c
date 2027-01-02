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
#include "motion_control_bus.h"
#include "motion_duty.h"
#include "motion_silence.h"
#include "motion_start.h"
#include "motor_bus_close.h"
#include "motor_bus_repair.h"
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
#define LOOK_MS 5            /* how often the commands are looked at while the bus is silent */
#define LOOK_OFTEN_US 100000 /* so long the bus is tried each time, and then once per round */
#define HISTORY 20           /* rounds in 0.2 s at the highest rate */
#define WAITING_FAILURES 4

static const char *TAG = "motion";

typedef enum { STOP, DUTY, DRIVE } motion_mode_t;

typedef struct {
    motion_mode_t mode;
    float a, b, blade; /* duty: left, right, blade. drive: m/s, rad/s, turns per second */
    int64_t time_us;
    bool clear_fault;
} command_t;

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next seven */
static command_t s_command;
static motion_status_t s_shared;
static motion_control_bus_count_t s_shared_count;
static motion_control_bus_failure_t s_waiting[WAITING_FAILURES];
static unsigned s_first, s_end; /* of s_waiting */
static float s_silence;
static TaskHandle_t s_task;

/* Only the motion task uses these. */
static motion_status_t s_now;
static shaft_motion_t s_shaft[MOTION_SHAFTS];
static float s_integral[MOTION_SHAFTS];
static float s_blocked[MOTION_SHAFTS];
static int s_failed_rounds;
static int64_t s_opened_us;
static motion_control_bus_count_t s_count;
static float s_history[HISTORY][MOTION_SHAFTS]; /* duty */
static unsigned s_rounds;

/* From the first failed round to the next good one */
static struct {
    int64_t since_us;  /* 0: the last round was good */
    bool silent;       /* the parts do not all answer yet, so there is no normal round */
    bool driver_ready; /* motor_bus */
    bool blade_wanted; /* when it began, or since then */
    bool noted;        /* a message failed, so there is a record */
    int64_t failed_us, next_look_us;
    motion_control_bus_failure_t record;
} s_failure;

static void halt(void)
{
    memset(s_now.duty, 0, sizeof s_now.duty);
    memset(s_now.target, 0, sizeof s_now.target);
    memset(s_integral, 0, sizeof s_integral);
    memset(s_blocked, 0, sizeof s_blocked);
}

static float tolerance(void) { return storage_settings_get(SETTING_BUS_SILENCE); }

static bool powered(void) { return s_now.duty[0] != 0 || s_now.duty[1] != 0 || s_now.duty[2] != 0; }

static void switch_off(void)
{
    motor_output_driver_close();
    if (powered() && s_failure.noted && s_failure.record.off_us < 0) s_failure.record.off_us = esp_timer_get_time() - s_failure.failed_us;
    halt();
}

static void end_failure(bool gave_up)
{
    motion_control_bus_failure_t *r = &s_failure.record;
    if (s_failure.noted) {
        r->lasted_us = esp_timer_get_time() - s_failure.failed_us;
        for (int i = 0; !gave_up && i < MOTION_CONTROL_BUS_PARTS; i++) if (r->answer_us[i] < 0) r->answer_us[i] = r->lasted_us;
        r->gave_up = gave_up;
        portENTER_CRITICAL(&s_lock);
        if (s_end - s_first == WAITING_FAILURES) s_first++;
        s_waiting[s_end++ % WAITING_FAILURES] = *r;
        portEXIT_CRITICAL(&s_lock);
    }
    memset(&s_failure, 0, sizeof s_failure);
}

static void bus_failed(bool running)
{
    switch_off();
    motor_bus_close();
    s_now.bus_ready = false;
    end_failure(true);
    if (!running) return;
    if (s_now.fault == MOTION_OK) s_now.fault = MOTION_BUS_FAILED;
    ESP_LOGE(TAG, "I2C failed, motors off");
}

static void open_bus(int64_t now)
{
    static bool s_told; /* once is enough: the log for the server is small */
    if (s_opened_us && now - s_opened_us < REOPEN_US) return;
    s_opened_us = now;
    esp_err_t err = motor_output_driver_open();
    if (err == ESP_OK) err = encoder_driver_open();
    if (err != ESP_OK) {
        motor_output_driver_close();
        motor_bus_close();
        if (!s_told) ESP_LOGW(TAG, "motor side does not answer: %s", esp_err_to_name(err));
        s_told = true;
        return;
    }
    for (int i = 0; i < MOTION_SHAFTS; i++) shaft_motion_reset(&s_shaft[i]);
    s_failed_rounds = 0;
    s_told = false;
    s_now.bus_ready = true;
    ESP_LOGI(TAG, "motor side ready");
}

static bool read_shafts(bool *message_failed)
{
    shaft_motion_reading_t pair[MOTION_SHAFTS][2];
    *message_failed = false;
    for (int n = 0; n < 2; n++) {
        for (int i = 0; i < MOTION_SHAFTS; i++) {
            if (encoder_driver_read(i, &pair[i][n].angle) != ESP_OK) {
                s_now.read_errors++;
                *message_failed = true;
                return false;
            }
            pair[i][n].time_us = esp_timer_get_time();
        }
    }
    bool all = true;
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        if (!shaft_motion_update(&s_shaft[i], pair[i])) {
            s_now.read_errors++;
            s_count.apart++;
            all = false;
        }
        s_now.speed[i] = s_shaft[i].speed;
        s_now.turns[i] = s_shaft[i].turns;
    }
    return all;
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

/* Takes the last command. True: the motors can run */
static bool obey(int64_t now, command_t *command)
{
    *command = take_command(now);
    if (command->clear_fault) {
        s_now.cycle_max_ms = s_now.round_max_ms = 0;
        /* After a fault, set the motor side up again: a PWM board that lost its power looks like a stall. */
        if (s_now.fault != MOTION_OK) s_now.bus_ready = false;
        s_now.fault = MOTION_OK;
    }
    return command->mode != STOP && s_now.fault == MOTION_OK;
}

/* While the bus is silent: the motors keep their power, or all of them go off. */
static void mind_outputs(void)
{
    if (tolerance() == 0) return;
    command_t command;
    const bool running = obey(esp_timer_get_time(), &command);
    const bool released = command.a == 0 && command.b == 0 && (s_now.duty[MOTION_LEFT] != 0 || s_now.duty[MOTION_RIGHT] != 0);
    s_failure.blade_wanted |= command.blade != 0;
    const bool blade_off = command.blade == 0 && (s_failure.blade_wanted || s_now.duty[MOTION_BLADE] != 0);
    if (!running || released || blade_off || !motor_output_driver_ioctl_hold()) switch_off();
}

static float largest_change(void)
{
    float change = 0;
    const unsigned rounds = 0.2f * storage_settings_get(SETTING_ROUNDS_PER_S);
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        float low = s_now.duty[i], high = low;
        for (unsigned n = 0; n < rounds && n < s_rounds; n++) {
            const float duty = s_history[(s_rounds - 1 - n) % HISTORY][i];
            low = fminf(low, duty);
            high = fmaxf(high, duty);
        }
        change = fmaxf(change, high - low);
    }
    return change;
}

static void note(const motor_bus_repair_t *failed)
{
    if (s_failure.noted) return;
    s_failure.noted = true;
    s_failure.failed_us = esp_timer_get_time();
    s_count.failures++;
    motion_control_bus_failure_t *r = &s_failure.record;
    *r = (motion_control_bus_failure_t){.number = s_count.failures,
                                        .part = (motion_control_bus_part_t)failed->chip,
                                        .writing = failed->writing,
                                        .sda = failed->sda,
                                        .scl = failed->scl,
                                        .err = failed->err,
                                        .us = failed->us,
                                        .duty_change = largest_change(),
                                        .off_us = -1};
    memcpy(r->duty, s_now.duty, sizeof r->duty);
    for (int i = 0; i < MOTION_CONTROL_BUS_PARTS; i++) r->answer_us[i] = -1;
}

/* After each failed message. The outputs go off before clock pulses, and when their registers are not certain. */
static void renew_driver(void)
{
    motor_bus_repair_t failed;
    motor_bus_repair_read(&failed);
    note(&failed);
    const bool held = motor_bus_repair_ioctl_held();
    if (held || !failed.certain) motor_output_driver_close();
    s_failure.driver_ready = motor_bus_repair_ioctl_renew(held) == ESP_OK;
}

static void answered(motion_control_bus_part_t part)
{
    if (s_failure.record.answer_us[part] < 0) s_failure.record.answer_us[part] = esp_timer_get_time() - s_failure.failed_us;
}

/* The hub comes first, and nothing is written before this: a selected channel would hide that it restarted. */
static bool ask_hub(void)
{
    static const motion_control_bus_state_t name[] = {
        [MOTOR_BUS_REPAIR_KEPT] = MOTION_CONTROL_BUS_KEPT, [MOTOR_BUS_REPAIR_RESTARTED] = MOTION_CONTROL_BUS_RESTARTED, [MOTOR_BUS_REPAIR_UNCLEAR] = MOTION_CONTROL_BUS_UNCLEAR};
    uint8_t channels;
    motor_bus_repair_state_t state;
    if (motor_bus_repair_ioctl_hub(&channels, &state) != ESP_OK) return false;
    motion_control_bus_failure_t *r = &s_failure.record;
    if (r->hub_state == MOTION_CONTROL_BUS_NO_ANSWER) {
        r->hub = channels;
        r->hub_state = name[state];
    }
    answered(MOTION_CONTROL_BUS_HUB);
    return true;
}

static bool ask_pwm(motor_output_driver_state_t *state)
{
    static const motion_control_bus_state_t name[] = {
        [MOTOR_OUTPUT_DRIVER_KEPT] = MOTION_CONTROL_BUS_KEPT, [MOTOR_OUTPUT_DRIVER_RESTARTED] = MOTION_CONTROL_BUS_RESTARTED, [MOTOR_OUTPUT_DRIVER_UNCLEAR] = MOTION_CONTROL_BUS_UNCLEAR};
    uint8_t mode;
    if (motor_output_driver_read(&mode, state) != ESP_OK) return false;
    motion_control_bus_failure_t *r = &s_failure.record;
    if (r->pwm_state == MOTION_CONTROL_BUS_NO_ANSWER) {
        r->pwm = mode;
        r->pwm_state = name[*state];
    }
    answered(MOTION_CONTROL_BUS_PWM);
    return true;
}

/* Asks every part of the bus. True: all of them work. set_up: also set up a PWM board that lost its settings */
static bool look(bool set_up)
{
    bool all = true;
    for (int part = 0; part < MOTION_CONTROL_BUS_PARTS; part++) {
        mind_outputs();
        if (!s_failure.driver_ready) renew_driver();
        if (!s_failure.driver_ready) return false;
        bool ok;
        if (part == MOTION_CONTROL_BUS_HUB) {
            ok = ask_hub();
        } else if (part == MOTION_CONTROL_BUS_PWM) {
            motor_output_driver_state_t state;
            ok = ask_pwm(&state);
            if (ok && state != MOTOR_OUTPUT_DRIVER_KEPT) {
                switch_off();
                all = set_up && (ok = motor_output_driver_open() == ESP_OK);
            }
        } else {
            uint16_t angle;
            ok = encoder_driver_read(part - MOTION_CONTROL_BUS_LEFT, &angle) == ESP_OK;
            if (ok) answered(part);
        }
        if (ok) continue;
        all = false;
        renew_driver();
        if (part == MOTION_CONTROL_BUS_HUB) return false;
    }
    mind_outputs();
    return all;
}

static void round_failed(int64_t now, const command_t *command)
{
    if (s_failure.since_us) return;
    s_failure.since_us = now;
    s_failure.blade_wanted = command->blade != 0;
}

/* A disturbed command must not end a run: the same one goes out again at once. */
static bool write_again(void)
{
    renew_driver();
    motor_output_driver_state_t state;
    if (!s_failure.driver_ready || !ask_hub() || !ask_pwm(&state)) return false;
    if (state == MOTOR_OUTPUT_DRIVER_KEPT) return motor_output_driver_write(s_now.duty) == ESP_OK;
    switch_off();
    return false;
}

static void look_again(int64_t now, bool running)
{
    mind_outputs();
    if (now - s_failure.since_us >= tolerance() * 1e6f) {
        bus_failed(running);
        return;
    }
    if (now < s_failure.next_look_us) return;
    s_failure.silent = !look(true);
    const bool often = now - s_failure.since_us < LOOK_OFTEN_US;
    s_failure.next_look_us = often ? 0 : now + (int64_t)(1e6f / storage_settings_get(SETTING_ROUNDS_PER_S));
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

    command_t command;
    const bool running = obey(now, &command);
    if (!s_now.bus_ready) {
        halt();
        if (s_failure.since_us) {
            motor_bus_close();
            end_failure(true);
        }
        open_bus(now);
        return;
    }
    if (!running) motor_output_driver_close(); /* before the readings: a silent bus must not delay it */
    if (s_failure.silent) {
        look_again(now, running);
        return;
    }
    bool message_failed;
    if (read_shafts(&message_failed)) {
        if (s_failure.since_us) end_failure(false);
        s_failed_rounds = 0;
    } else {
        round_failed(now, &command);
        if (message_failed) {
            renew_driver();
            s_failure.silent = !look(false) && tolerance() > 0;
        }
        s_failed_rounds++;
        if (tolerance() > 0 ? now - s_failure.since_us >= tolerance() * 1e6f : s_failed_rounds >= READ_TRIES) {
            bus_failed(running);
            return;
        }
        mind_outputs();
        if (tolerance() > 0) return;
    }
    const bool was_on = powered();
    if (running) {
        follow(&command, &size, dt);
        check_stall(dt);
    } else {
        halt();
    }
    memcpy(s_history[s_rounds++ % HISTORY], s_now.duty, sizeof s_now.duty);
    s_count.powered += powered();
    if (!(powered() || was_on) || motor_output_driver_write(s_now.duty) == ESP_OK) return;
    round_failed(now, &command);
    if (write_again()) return;
    if (tolerance() == 0) {
        bus_failed(running);
        return;
    }
    renew_driver();
    s_failure.silent = true;
    mind_outputs();
}

static void take_silence(void)
{
    portENTER_CRITICAL(&s_lock);
    const float seconds = s_silence;
    s_silence = 0;
    portEXIT_CRITICAL(&s_lock);
    if (seconds > 0) motor_bus_repair_ioctl_silence(seconds);
}

static void count_messages(void)
{
    _Static_assert((int)MOTION_CONTROL_BUS_PARTS == (int)MOTOR_BUS_CHIPS, "the same parts in the same order");
    motor_bus_repair_t bus;
    motor_bus_repair_read(&bus);
    memcpy(s_count.messages, bus.messages, sizeof s_count.messages);
    memcpy(s_count.failed, bus.failed, sizeof s_count.failed);
}

static void run(void *arg)
{
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    TickType_t wake = xTaskGetTickCount();
    int64_t last = esp_timer_get_time();
    for (;;) {
        const int64_t now = esp_timer_get_time();
        const float between = (now - last) * 1e-6f, rounds_per_s = storage_settings_get(SETTING_ROUNDS_PER_S);
        last = now;
        s_now.cycle_max_ms = fmaxf(s_now.cycle_max_ms, between * 1000);
        take_silence();
        cycle(now, s_failure.since_us && tolerance() > 0 ? 1 / rounds_per_s : between); /* a silent time is not one long step */
        s_now.round_max_ms = fmaxf(s_now.round_max_ms, (esp_timer_get_time() - now) * 1e-3f);
        count_messages();
        portENTER_CRITICAL(&s_lock);
        s_shared = s_now;
        s_shared_count = s_count;
        portEXIT_CRITICAL(&s_lock);
        esp_task_wdt_reset();
        const int wait_ms = s_failure.since_us && tolerance() > 0 ? LOOK_MS : (int)(1000 / rounds_per_s);
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(wait_ms))) {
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

esp_err_t motion_silence_init(void) { return motion_init(); }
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

esp_err_t motion_silence_start(float seconds)
{
    if (!(seconds > 0 && seconds <= 2)) return ESP_ERR_INVALID_ARG;
    portENTER_CRITICAL(&s_lock);
    s_silence = seconds;
    portEXIT_CRITICAL(&s_lock);
    return ESP_OK;
}

void motion_control_bus_read(motion_control_bus_count_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_shared_count;
    portEXIT_CRITICAL(&s_lock);
}

bool motion_control_bus_next(motion_control_bus_failure_t *out)
{
    portENTER_CRITICAL(&s_lock);
    const bool found = s_first != s_end;
    if (found) *out = s_waiting[s_first++ % WAITING_FAILURES];
    portEXIT_CRITICAL(&s_lock);
    return found;
}
