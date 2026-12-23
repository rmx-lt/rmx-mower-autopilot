#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "battery_last.h"
#include "certificate.h"
#include "certificate_edit.h"
#include "control.h"
#include "control_borrow.h"
#include "control_local.h"
#include "control_message.h"
#include "control_receive.h"
#include "control_start.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gnss.h"
#include "internet.h"
#include "internet_clock.h"
#include "internet_motors.h"
#include "motion.h"
#include "mower_mode.h"
#include "storage_boot.h"
#include "storage_edit.h"
#include "storage_list.h"
#include "storage_settings.h"
#include "update.h"

#define TICK_MS 20
#define TICKS_PER_TELEMETRY 10
#define RESTART_US 1000000 /* the answer reaches the other side before the connections end */
#define PI 3.14159265f
#define STANDS 0.5f /* turns per second of a shaft */
#define UPDATE_SIGNAL_DBM -105 /* below it, a download breaks off again and again */
#define REMEMBERED 64 /* shortcut: more commands than this in 2 minutes drop the oldest id. Raise it if a side sends that many */

typedef struct {
    control_side_t side;
    char id[65];
    char *ack;
} remembered_t;

typedef struct {
    const char *code; /* NULL: none */
    const char *text;
    bool motor_side;
} fault_t;

typedef struct {
    mower_mode_kind_t mode;
    int control;
    const char *fault;
    float limit[CONTROL_MESSAGE_LIMITS];
    uint32_t cert_until;
    char previous[32];
    unsigned new_certs; /* the side that sent one gets the state, also if the end is the same */
} shown_t;

static TaskHandle_t s_task;
static SemaphoreHandle_t s_mutex; /* everything below */
static mower_mode_t s_mode;
static fault_t s_fault;
static control_send_t s_send[CONTROL_SIDES];
static control_wake_t s_wake[CONTROL_SIDES];
static remembered_t *s_remembered; /* REMEMBERED of them. The driver of the Wi-Fi chip needs the static memory */
static unsigned s_next_remembered;
static float s_blade_rpm; /* counts while the blade is switched on */
static float s_new_limit[CONTROL_MESSAGE_LIMITS]; /* not in flash yet, or negative */
static certificate_edit_t s_new_cert; /* the parts that came over the link */
static unsigned s_new_certs;
static int64_t s_restart_us; /* 0: no restart */
static shown_t s_shown;
static update_status_t s_update;
static bool s_update_told; /* its final ack is sent, and the flash does not know it yet */
static motion_status_t s_motion;
static battery_status_t s_battery;
static unsigned s_events = 1; /* 0 is the event of the start, when nobody listens yet */

_Static_assert(CONTROL_MESSAGE_IN_IDLE == 1 << MOWER_MODE_IDLE && CONTROL_MESSAGE_IN_MANUAL == 1 << MOWER_MODE_MANUAL &&
                   CONTROL_MESSAGE_IN_FAULT == 1 << MOWER_MODE_FAULT, "mower_mode_allows reads the modes of the messages");

static void lock(void) { xSemaphoreTake(s_mutex, portMAX_DELAY); }
static void unlock(void) { xSemaphoreGive(s_mutex); }

static double clock_now(void)
{
    double now;
    return internet_clock_read(&now) ? now : 0;
}

static void send(control_side_t only, const char *type, char *json)
{
    for (unsigned side = 0; json && side < CONTROL_SIDES; side++) {
        if (s_send[side] && (only == CONTROL_NONE || only == side)) s_send[side](type, json);
    }
    free(json);
}

static void send_event(const char *event, const char *code, const char *text)
{
    send(CONTROL_NONE, "event", control_message_write_event(storage_boot_count(), s_events++, event, code, text, clock_now()));
}

static float limit(int i) { return s_new_limit[i] >= 0 ? s_new_limit[i] : storage_settings_get(SETTING_LIMIT_MAX + i); }

static shown_t show(void)
{
    shown_t now;
    memset(&now, 0, sizeof now); /* also the padding: memcmp reads it */
    now.mode = s_mode.mode;
    now.control = s_mode.control;
    now.fault = s_fault.code;
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) now.limit[i] = limit(i);
    now.cert_until = certificate_until();
    now.new_certs = s_new_certs;
    strcpy(now.previous, s_update.previous);
    return now;
}

static void send_state(control_side_t only)
{
    static const char *const mode[] = {"idle", "manual", "fault"};
    static const char *const control[] = {NULL, "server", "link"};
    control_message_state_t state = {
        .boot = storage_boot_count(),
        .firmware = esp_app_get_description()->version,
        .previous = s_update.previous[0] ? s_update.previous : NULL,
        .partition = esp_ota_get_running_partition()->label,
        .mode = mode[s_mode.mode],
        .control = control[s_mode.control],
        .fault = s_fault.code,
        .fault_text = s_fault.text,
        .cert_until = certificate_until(),
    };
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) state.limit[i] = limit(i);
    send(only, "state", control_message_write_state(&state, clock_now()));
}

static void send_changes(void)
{
    update_read(&s_update);
    const shown_t now = show();
    if (memcmp(&now, &s_shown, sizeof now) == 0) return;
    s_shown = now;
    send_state(CONTROL_NONE);
}

static control_message_position_t read_position(bool backward)
{
    gnss_position_t p;
    gnss_read(&p);
    return (control_message_position_t){
        .latitude = p.latitude,
        .longitude = p.longitude,
        .heading = backward ? fmodf(p.direction + 180, 360) : p.direction,
        .height = p.height,
        .speed = p.speed,
        .accuracy = p.accuracy,
        .correction_age = p.correction_age,
        .fix = p.answers ? (int)p.fix : -1,
        .satellites = p.answers ? (int)p.satellites : -1,
    };
}

static void send_telemetry(void)
{
    const float around = PI * storage_settings_get(SETTING_WHEEL_DIAMETER), ratio = storage_settings_get(SETTING_WHEEL_RATIO);
    const float left = s_motion.speed[MOTION_LEFT] / ratio, right = s_motion.speed[MOTION_RIGHT] / ratio;
    internet_status_t internet;
    internet_read(&internet);
    const control_message_telemetry_t telemetry = {
        .boot = storage_boot_count(),
        .position = read_position(left + right < 0),
        .volts = s_battery.average,
        .level = s_battery.level,
        .speed = {left * around, right * around},
        .rpm = {left * 60, right * 60, s_motion.speed[MOTION_BLADE] * 60},
        .blade = s_mode.test == MOWER_MODE_NO_TEST ? s_mode.blade : s_motion.duty[MOTION_BLADE] != 0,
        .signal_dbm = internet.signal_dbm,
    };
    send(CONTROL_NONE, "telemetry", control_message_write_telemetry(&telemetry, clock_now()));
}

static void expire(int64_t now)
{
    if (!mower_mode_expire(&s_mode, now)) return;
    motion_stop();
    send_event("drive_timeout", NULL, NULL);
}

static void drive(void)
{
    const float max = limit(0), manual = limit(CONTROL_MESSAGE_LIMITS - 1);
    const float top = fminf(max > 0 ? max : INFINITY, manual > 0 ? manual : INFINITY);
    const float top_turn = 2 * top / storage_settings_get(SETTING_TRACK_WIDTH); /* on the spot, the wheels then run at top */
    motion_drive(fminf(fmaxf(s_mode.forward, -top), top), fminf(fmaxf(s_mode.turn, -top_turn), top_turn), s_mode.blade ? s_blade_rpm : 0);
}

static void fail(fault_t fault)
{
    s_fault = fault;
    mower_mode_fail(&s_mode);
    motion_stop();
    send_event("fault", fault.code, fault.text);
}

static void watch(void)
{
    if (s_mode.mode == MOWER_MODE_FAULT || s_mode.test != MOWER_MODE_NO_TEST) return; /* a test reports its own faults */
    switch (s_motion.fault) {
    case MOTION_MOTOR_STALL_LEFT: fail((fault_t){.code = "motor_stall", .text = "The left wheel does not turn"}); return;
    case MOTION_MOTOR_STALL_RIGHT: fail((fault_t){.code = "motor_stall", .text = "The right wheel does not turn"}); return;
    case MOTION_BLADE_STALL: fail((fault_t){.code = "blade_stall", .text = "The blade does not turn"}); return;
    case MOTION_BUS_FAILED: fail((fault_t){.code = "internal", .text = "The motor side does not answer on I2C", .motor_side = true}); return;
    case MOTION_OK: break;
    }
}

static bool fault_remains(void)
{
    motion_read(&s_motion);
    return s_fault.motor_side && !s_motion.bus_ready;
}

/* Returns the error code of the ack, or NULL. */
static const char *move(control_side_t side, mower_mode_command_t command, const char **text)
{
    if (command == MOWER_MODE_CLEAR_FAULT && fault_remains()) {
        *text = s_fault.text;
        return s_fault.code;
    }
    if (command == MOWER_MODE_STOP) update_cancel();
    const mower_mode_kind_t before = s_mode.mode;
    const mower_mode_result_t result = mower_mode_obey(&s_mode, side, command);
    if (command == MOWER_MODE_STOP || s_mode.mode != before) motion_stop();
    if (before == MOWER_MODE_FAULT && s_mode.mode != before) {
        s_fault = (fault_t){0};
        send_event("fault_cleared", NULL, NULL);
    }
    if (result == MOWER_MODE_DONE) return NULL;
    *text = result == MOWER_MODE_TEST_RUNS ? "A test over USB runs" : "The blade needs setpoints that arrive";
    return "failed";
}

static bool motors_off(void)
{
    for (int i = 0; i < MOTION_SHAFTS; i++) if (s_motion.duty[i] != 0) return false;
    return true;
}

static const char *take_certificate(const control_message_command_t *c, const char **text, control_message_result_t *result)
{
    if (!certificate_edit_add(&s_new_cert, c->part, c->parts, c->data)) return "bad_request";
    if (c->part < c->parts) {
        *result = (control_message_result_t){.key = "part", .number = c->part};
        return NULL;
    }
    motion_read(&s_motion);
    if (s_mode.test != MOWER_MODE_NO_TEST || !motors_off()) {
        certificate_edit_drop(&s_new_cert);
        *text = "A test over USB runs, or the motors are not off yet";
        return "failed";
    }
    const esp_err_t err = certificate_edit_save(&s_new_cert, text);
    if (err != ESP_OK) return err == ESP_ERR_INVALID_ARG ? "bad_cert" : "failed";
    s_new_certs++;
    *result = (control_message_result_t){.key = "cert_until", .number = certificate_until()};
    return NULL;
}

static const control_message_lte_t *read_lte(void)
{
    static control_message_lte_t lte;
    internet_status_t internet;
    internet_read(&internet);
    lte = (control_message_lte_t){internet.online, internet.seconds, internet.signal_dbm, internet.error};
    return &lte;
}

/* Also after the motors got no power any more, the blade turns for a while. Without the motor bus, nobody knows it. */
static bool shafts_stand(void)
{
    for (int i = 0; i < MOTION_SHAFTS; i++) if (s_motion.bus_ready && fabsf(s_motion.speed[i]) > STANDS) return false;
    return motors_off();
}

static const char *start_update(const control_message_command_t *c, const char **text, control_message_result_t *result)
{
    if (s_mode.test != MOWER_MODE_NO_TEST) {
        *text = "A test over USB runs";
        return "failed";
    }
    if (strcmp(c->version, esp_app_get_description()->version) == 0) return "same_version";
    internet_status_t internet;
    internet_read(&internet);
    if (internet.signal_dbm && internet.signal_dbm < UPDATE_SIGNAL_DBM) return "low_signal";
    motion_stop();
    update_order_t order = {.size = c->size};
    strcpy(order.id, c->id);
    strcpy(order.version, c->version);
    strcpy(order.file, c->file);
    update_begin(&order);
    result->accepted = true;
    return NULL;
}

static bool may_run_during_update(control_message_kind_t kind) { return kind == CONTROL_MESSAGE_STOP || kind == CONTROL_MESSAGE_NETWORK; }

static bool works_for(control_side_t side, const control_message_command_t *c)
{
    switch (c->rule.sides) {
    case CONTROL_MESSAGE_ONLY_SERVER: return side == CONTROL_SERVER;
    case CONTROL_MESSAGE_ONLY_LINK: return side == CONTROL_LINK;
    case CONTROL_MESSAGE_EACH_SIDE: break;
    }
    return true;
}

static bool limits_fit(const control_message_command_t *c)
{
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) {
        if (c->change[i] == CONTROL_MESSAGE_SET && c->limit[i] > storage_list_item(SETTING_LIMIT_MAX + i).max) return false;
    }
    return true;
}

/* The errors that every command can have. Wiki Mower-Protocol fixes their order. NULL: none */
static const char *refuse(control_side_t side, const control_message_command_t *c)
{
    if (!c->id[0]) return "bad_request";
    if (c->kind == CONTROL_MESSAGE_UNKNOWN || !works_for(side, c)) return "unknown_cmd";
    if (c->kind == CONTROL_MESSAGE_BAD || !limits_fit(c)) return "bad_request";
    if (c->expires_at) {
        const double now = clock_now();
        if (!now) return "no_clock";
        if (now > c->expires_at) return "expired";
    }
    update_read(&s_update);
    if (s_update.busy && !may_run_during_update(c->kind)) return "busy";
    switch (mower_mode_allows(&s_mode, side, c->rule.modes, c->rule.without_control)) {
    case MOWER_MODE_NOT_IN_CONTROL: return "not_in_control";
    case MOWER_MODE_WRONG_MODE: return "wrong_mode";
    default: return NULL;
    }
}

static const char *plan_restart(const char **text)
{
    if (s_mode.test != MOWER_MODE_NO_TEST) {
        *text = "A test over USB runs";
        return "failed";
    }
    s_restart_us = esp_timer_get_time() + RESTART_US;
    return NULL;
}

static const char *obey(control_side_t side, const control_message_command_t *c, const char **text, control_message_result_t *result)
{
    switch (c->kind) {
    case CONTROL_MESSAGE_OTA: return s_update.id[0] || s_restart_us ? "busy" : start_update(c, text, result);
    case CONTROL_MESSAGE_STOP: return move(side, MOWER_MODE_STOP, text);
    case CONTROL_MESSAGE_MANUAL_START: return move(side, MOWER_MODE_MANUAL_START, text);
    case CONTROL_MESSAGE_MANUAL_STOP: return move(side, MOWER_MODE_MANUAL_STOP, text);
    case CONTROL_MESSAGE_CLEAR_FAULT: return move(side, MOWER_MODE_CLEAR_FAULT, text);
    case CONTROL_MESSAGE_CERT: return take_certificate(c, text, result);
    case CONTROL_MESSAGE_RESTART: return plan_restart(text);
    case CONTROL_MESSAGE_NETWORK: result->lte = read_lte(); return NULL;
    case CONTROL_MESSAGE_BLADE: {
        const char *error = move(side, c->on ? MOWER_MODE_BLADE_ON : MOWER_MODE_BLADE_OFF, text);
        if (!error) s_blade_rpm = c->rpm;
        return error;
    }
    default: break;
    }
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) {
        if (c->change[i] == CONTROL_MESSAGE_SET) s_new_limit[i] = c->limit[i];
        if (c->change[i] == CONTROL_MESSAGE_DEFAULT) s_new_limit[i] = storage_list_item(SETTING_LIMIT_MAX + i).initial;
    }
    static float limits[CONTROL_MESSAGE_LIMITS];
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) limits[i] = limit(i);
    result->limits = limits;
    return NULL;
}

static remembered_t *find(control_side_t side, const char *id)
{
    for (int i = 0; id[0] && i < REMEMBERED; i++) {
        if (s_remembered[i].side == side && strcmp(s_remembered[i].id, id) == 0) return &s_remembered[i];
    }
    return NULL;
}

/* Sends the ack and keeps it for the same id. */
static void answer(control_side_t side, const char *id, char *ack)
{
    if (ack && s_send[side]) s_send[side]("cmd/ack", ack);
    if (!id[0]) {
        free(ack);
        return;
    }
    remembered_t *r = find(side, id);
    if (!r) r = &s_remembered[s_next_remembered++ % REMEMBERED];
    free(r->ack);
    r->side = side;
    r->ack = ack;
    strcpy(r->id, id);
}

static void answer_update(control_message_result_t result)
{
    control_message_command_t ota = {.cmd = "ota"};
    strcpy(ota.id, s_update.id);
    answer(CONTROL_SERVER, ota.id, control_message_write_ack(&ota, s_update.error, s_update.text, result, clock_now()));
}

static void follow_update(void)
{
    update_motors_set(shafts_stand());
    update_read(&s_update);
    if (!s_update.ended) return;
    if (!s_update_told && s_send[CONTROL_SERVER]) {
        const control_message_update_t done = {esp_app_get_description()->version, s_update.previous, esp_ota_get_running_partition()->label};
        send_changes(); /* the server then knows the new version before the final ack */
        answer_update((control_message_result_t){.update = s_update.error ? NULL : &done});
        s_update_told = true;
    }
    if (!s_update_told || s_mode.mode == MOWER_MODE_MANUAL || s_mode.test != MOWER_MODE_NO_TEST || !motors_off()) return;
    update_close();
    s_update_told = false;
}

static void receive_command(control_side_t side, const char *json)
{
    control_message_command_t command;
    control_message_read_command(json, &command);
    const remembered_t *known = find(side, command.id);
    if (known) {
        if (known->ack && s_send[side]) s_send[side]("cmd/ack", known->ack);
        free(command.data);
        return;
    }
    /* Control does not notice that a closed side is gone. The sender repeats what got no answer. */
    if (!s_send[side] && command.kind != CONTROL_MESSAGE_STOP) {
        free(command.data);
        return;
    }
    const char *text = NULL;
    control_message_result_t result = {0};
    const char *error = refuse(side, &command);
    if (!error) error = obey(side, &command, &text, &result);
    free(command.data);
    answer(side, command.id, control_message_write_ack(&command, error, text, result, clock_now()));
}

/* A write to the flash stops both cores for a moment, so it waits until the motors are off. */
static void save_limits(void)
{
    if (s_mode.mode == MOWER_MODE_MANUAL || s_mode.test != MOWER_MODE_NO_TEST || !motors_off()) return;
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) {
        if (s_new_limit[i] < 0) continue;
        if (storage_edit_set(SETTING_LIMIT_MAX + i, s_new_limit[i]) == ESP_OK) s_new_limit[i] = -1;
    }
}

/* Something can start in the time before the restart. True when all of it ended. */
static bool restart_is_due(void)
{
    if (!s_restart_us || esp_timer_get_time() < s_restart_us) return false;
    const char *text;
    move(CONTROL_NONE, MOWER_MODE_STOP, &text);
    return s_mode.test == MOWER_MODE_NO_TEST && motors_off();
}

static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    for (unsigned tick = 0;; tick++) {
        lock();
        motion_read(&s_motion);
        internet_motors_set(!motors_off());
        battery_last_read(&s_battery);
        watch();
        expire(esp_timer_get_time());
        if (s_mode.moving) drive();
        const bool restart = restart_is_due();
        save_limits();
        follow_update();
        send_changes();
        if (tick % TICKS_PER_TELEMETRY == 0) send_telemetry();
        control_wake_t wake_side[CONTROL_SIDES];
        memcpy(wake_side, s_wake, sizeof wake_side);
        unlock();
        if (restart) esp_restart();
        for (int side = 0; side < CONTROL_SIDES; side++) if (wake_side[side]) wake_side[side]();
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS))) wake = xTaskGetTickCount();
    }
}

esp_err_t control_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = certificate_init(); /* first: it can make a key, and the battery then uses the ADC for good */
    if (err == ESP_OK) err = motion_init();
    if (err == ESP_OK) err = battery_last_init();
    if (err == ESP_OK) err = gnss_init();
    if (err == ESP_OK) err = internet_motors_init();
    if (err == ESP_OK) err = storage_settings_init();
    if (err == ESP_OK) err = storage_edit_init();
    if (err == ESP_OK) err = storage_list_init();
    if (err == ESP_OK) err = storage_boot_init();
    if (err == ESP_OK) err = certificate_edit_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = internet_clock_init();
    if (err == ESP_OK) err = update_init();
    if (err != ESP_OK) return err;
    if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
    if (!s_remembered) s_remembered = calloc(REMEMBERED, sizeof *s_remembered);
    if (!s_mutex || !s_remembered) return ESP_ERR_NO_MEM;
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) s_new_limit[i] = -1;
    update_read(&s_update);
    if (s_update.id[0]) answer_update((control_message_result_t){.accepted = true}); /* the server can send the command again */
    s_shown = show();
    return xTaskCreate(run, "control", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t control_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

esp_err_t control_receive_init(void) { return control_init(); }

void control_open(control_side_t side, control_send_t send_message, control_wake_t wake)
{
    lock();
    s_send[side] = send_message;
    s_wake[side] = wake;
    send_state(side);
    unlock();
}

void control_close(control_side_t side)
{
    lock();
    s_send[side] = NULL;
    s_wake[side] = NULL;
    if (mower_mode_lose(&s_mode, side)) motion_stop();
    if (side == CONTROL_LINK) certificate_edit_drop(&s_new_cert);
    unlock();
}

void control_receive_message(control_side_t side, const char *type, const char *json)
{
    lock();
    if (strcmp(type, "cmd") == 0) {
        receive_command(side, json);
        send_changes();
    } else if (strcmp(type, "drive") == 0) {
        control_message_setpoint_t p;
        const int64_t now = esp_timer_get_time();
        expire(now);
        if (control_message_read_setpoint(json, &p) && mower_mode_steer(&s_mode, side, p.seq, p.forward, p.turn, now)) drive();
    }
    unlock();
}

esp_err_t control_local_init(void) { return control_init(); }

esp_err_t control_borrow_init(void) { return control_init(); }

bool control_borrow_take(void)
{
    lock();
    update_read(&s_update);
    const bool taken = !s_update.busy && mower_mode_lend(&s_mode);
    unlock();
    return taken;
}

void control_borrow_release(void)
{
    lock();
    s_mode.test = MOWER_MODE_NO_TEST;
    unlock();
}

bool control_local_held(void)
{
    lock();
    const bool held = s_mode.test == MOWER_MODE_TEST;
    unlock();
    return held;
}

void control_local_stop(void)
{
    const char *text;
    lock();
    move(CONTROL_NONE, MOWER_MODE_STOP, &text);
    unlock();
}

bool control_local_remote(void)
{
    lock();
    const bool remote = s_mode.mode == MOWER_MODE_MANUAL;
    unlock();
    return remote;
}
