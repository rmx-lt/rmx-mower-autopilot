#include <limits.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "axle_position.h"
#include "battery_last.h"
#include "battery_now.h"
#include "certificate.h"
#include "certificate_edit.h"
#include "control.h"
#include "control_borrow.h"
#include "control_catalogue.h"
#include "control_connection.h"
#include "control_event.h"
#include "control_local.h"
#include "control_message.h"
#include "control_receive.h"
#include "control_start.h"
#include "corrections.h"
#include "crash_report.h"
#include "esp_app_desc.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gateway_link_power.h"
#include "gateway_link_version.h"
#include "geometry.h"
#include "gnss.h"
#include "internet.h"
#include "internet_clock.h"
#include "internet_motors.h"
#include "kept_text.h"
#include "logbook_level.h"
#include "metric_table.h"
#include "monitor_task.h"
#include "motion.h"
#include "mower_mode.h"
#include "storage_boot.h"
#include "storage_caster_edit.h"
#include "storage_edit.h"
#include "storage_fill.h"
#include "storage_list.h"
#include "storage_settings.h"
#include "system_meter.h"
#include "update.h"

#define TICK_MS 20
#define TICKS_PER_TELEMETRY 10
#define TICKS_PER_SECOND (1000 / TICK_MS)
#define IDLE_PERIOD_S 10
#define TOPICS 32
#define RESTART_US 1000000 /* the answer reaches the other side before the connections end */
#define SETPOINT_AGE_S 1
#define FIX_HOLDS_US 1000000 /* a fix that jumps gives no events */
#define EVENT_MEMORY 4096 /* about 30 events. The oldest ones go first */
#define MEASURE_US 10000000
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
static axle_position_t s_axle = {.heading = NAN};
static gnss_position_t s_position = {.reading = UINT_MAX}; /* of the middle of the drive axle. The direction is the heading */
static system_meter_t *s_meter; /* the last measurement, or NULL */
static storage_fill_t s_fill;
static unsigned s_second; /* of the telemetry for the server. 0: each metric is due */
static uint32_t s_told[TOPICS][2]; /* the bytes up and down of each topic in the last telemetry */
static control_connection_read_t s_connection[CONTROL_SIDES];
static unsigned s_events; /* since the start */
/* shortcut: a loss of power loses the events that wait. To keep them, store them in flash while the motors are off */
RTC_NOINIT_ATTR static uint32_t s_event_memory[EVENT_MEMORY / sizeof(uint32_t)];
static kept_text_t *s_waiting; /* for the server */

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

static void send_event(control_message_event_t event)
{
    char *json = control_message_write_event(storage_boot_count(), s_events++, &event, clock_now());
    if (json) kept_text_add(s_waiting, json, strlen(json));
    send(CONTROL_LINK, "event", json);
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

static void read_wheels(const motion_status_t *m, float out[2])
{
    const float around = PI * geometry_get()->wheel_diameter / storage_settings_get(SETTING_WHEEL_RATIO);
    for (int i = 0; i < 2; i++) out[i] = m->speed[MOTION_LEFT + i] * around;
}

static void follow_position(void)
{
    static int64_t before;
    const axle_position_size_t size = {.track_width = geometry_get()->track_width, .ahead = geometry_get()->antenna.x};
    const int64_t now = esp_timer_get_time();
    float wheels[2];
    read_wheels(&s_motion, wheels);
    axle_position_roll(&s_axle, &size, wheels[0], wheels[1], before ? (now - before) * 1e-6f : 0);
    before = now;
    gnss_position_t p;
    gnss_read(&p);
    if (p.reading == s_position.reading) return;
    axle_position_look(&s_axle, &size, p.direction);
    p.direction = isfinite(p.latitude) ? s_axle.heading : NAN;
    if (isfinite(p.direction)) axle_position_move(&s_axle, &size, &p.latitude, &p.longitude);
    else p.accuracy = hypotf(p.accuracy, size.ahead); /* the axle can be on each side of the antenna */
    s_position = p;
}

static void follow_fix(int64_t now)
{
    static const char *const name[] = {"none", "single", "dgps", "rtk_float", "rtk_fixed"};
    static bool good, known;
    static int64_t since;
    const gnss_fix_t fix = s_position.answers ? s_position.fix : GNSS_FIX_NONE;
    if ((fix == GNSS_FIX_RTK_FIXED) == good) since = now;
    if (now - since < FIX_HOLDS_US) return;
    good = !good;
    since = now;
    if (known) send_event((control_message_event_t){.event = good ? "fix_regained" : "fix_lost", .fix = name[fix]});
    known = true; /* the first good fix was not lost before */
}

static void measure_position(double out[METRIC_TABLE_METRICS])
{
    const gnss_position_t p = s_position;
    out[METRIC_TABLE_LATITUDE] = p.latitude;
    out[METRIC_TABLE_LONGITUDE] = p.longitude;
    out[METRIC_TABLE_HEADING] = p.direction;
    out[METRIC_TABLE_HEIGHT] = p.height;
    out[METRIC_TABLE_GROUND_SPEED] = p.speed;
    out[METRIC_TABLE_FIX] = p.answers ? (double)p.fix : NAN;
    out[METRIC_TABLE_SATELLITES] = p.answers ? (double)p.satellites : NAN;
    out[METRIC_TABLE_ACCURACY] = p.accuracy;
    out[METRIC_TABLE_CORRECTION_AGE] = p.correction_age;
}

static void measure_shafts(const motion_status_t *m, double out[METRIC_TABLE_METRICS])
{
    const float ratio = storage_settings_get(SETTING_WHEEL_RATIO);
    float wheels[2];
    read_wheels(m, wheels);
    out[METRIC_TABLE_LEFT_SPEED] = wheels[0];
    out[METRIC_TABLE_RIGHT_SPEED] = wheels[1];
    out[METRIC_TABLE_LEFT_RPM] = m->speed[MOTION_LEFT] / ratio * 60;
    out[METRIC_TABLE_RIGHT_RPM] = m->speed[MOTION_RIGHT] / ratio * 60;
    out[METRIC_TABLE_BLADE_RPM] = m->speed[MOTION_BLADE] * 60;
}

static void measure_drive(double out[METRIC_TABLE_METRICS])
{
    measure_position(out);
    measure_shafts(&s_motion, out);
    out[METRIC_TABLE_BLADE_ON] = s_mode.test == MOWER_MODE_NO_TEST ? s_mode.blade : s_motion.duty[MOTION_BLADE] != 0;
}

static double signal(int dbm) { return dbm ? dbm : NAN; }

static void measure_network(double out[METRIC_TABLE_METRICS])
{
    internet_status_t internet;
    internet_read(&internet);
    out[METRIC_TABLE_SIGNAL] = signal(internet.signal_dbm);
    out[METRIC_TABLE_SENT] = internet.sent;
    out[METRIC_TABLE_RECEIVED] = internet.received;
    corrections_status_t corrections;
    corrections_read(&corrections);
    out[METRIC_TABLE_CORRECTIONS_SENT] = corrections.sent;
    out[METRIC_TABLE_CORRECTIONS_RECEIVED] = corrections.received;
}

static void measure_system(double out[METRIC_TABLE_METRICS])
{
    for (int i = METRIC_TABLE_LOAD; i <= METRIC_TABLE_TEMPERATURE; i++) out[i] = NAN;
    if (!s_meter) return;
    const system_meter_memory_t m = s_meter->internal;
    out[METRIC_TABLE_LOAD] = (s_meter->load[0] + s_meter->load[1]) / 2;
    out[METRIC_TABLE_LOAD_0] = s_meter->load[0];
    out[METRIC_TABLE_LOAD_1] = s_meter->load[1];
    out[METRIC_TABLE_MEMORY_FREE] = m.free;
    out[METRIC_TABLE_MEMORY_MIN_FREE] = m.min_free;
    out[METRIC_TABLE_MEMORY_LARGEST] = m.largest;
    out[METRIC_TABLE_MEMORY_USED] = 100 - 100.0 * m.free / m.total;
    out[METRIC_TABLE_SETTINGS_USED] = s_fill.settings;
    out[METRIC_TABLE_TEMPERATURE] = s_meter->temperature;
}

/* Only the topics that carried something since the last time: most of them carry one message for each connection. */
static unsigned count_topics(metric_table_topic_t out[2 * TOPICS])
{
    control_connection_t server = {0};
    if (s_connection[CONTROL_SERVER]) s_connection[CONTROL_SERVER](&server);
    unsigned count = 0;
    const char *topic;
    uint32_t now[2];
    for (unsigned i = 0; server.count && i < TOPICS && server.count(i, &topic, &now[0], &now[1]); i++) {
        for (int down = 0; down < 2; down++) {
            if (now[down] == s_told[i][down]) continue;
            s_told[i][down] = now[down];
            out[count++] = (metric_table_topic_t){topic, down ? "down" : "up", now[down]};
        }
    }
    return count;
}

/* The same metrics each time: a person who drives sees them at once. */
static void tell_link(void)
{
    static const uint32_t due = ((1U << METRIC_TABLE_LOAD) - 1) | 1U << METRIC_TABLE_SIGNAL;
    double value[METRIC_TABLE_METRICS];
    if (!s_send[CONTROL_LINK]) return;
    measure_drive(value);
    value[METRIC_TABLE_VOLTS] = s_battery.average;
    value[METRIC_TABLE_LEVEL] = s_battery.level;
    measure_network(value);
    send(CONTROL_LINK, "telemetry", metric_table_write_telemetry(storage_boot_count(), clock_now(), due, value, NULL, 0));
}

/* Each metric at its period, and in idle each 10 s or later. */
static void tell_server(void)
{
    double value[METRIC_TABLE_METRICS];
    metric_table_topic_t topics[2 * TOPICS];
    if (!s_send[CONTROL_SERVER]) return;
    const unsigned second = s_second++;
    uint32_t due = 0;
    for (unsigned i = 0; i < METRIC_TABLE_METRICS; i++) {
        unsigned period = metric_table_period(i);
        if (s_mode.mode == MOWER_MODE_IDLE && period < IDLE_PERIOD_S) period = IDLE_PERIOD_S;
        if (second % period == 0) due |= 1U << i;
    }
    if (!due) return;
    measure_drive(value);
    value[METRIC_TABLE_VOLTS] = s_battery.average;
    value[METRIC_TABLE_LEVEL] = s_battery.level;
    measure_network(value);
    measure_system(value);
    control_connection_t wifi = {0};
    if (due & 1U << METRIC_TABLE_PHONE_SIGNAL && s_connection[CONTROL_LINK]) s_connection[CONTROL_LINK](&wifi);
    value[METRIC_TABLE_PHONE_SIGNAL] = signal(wifi.signal_dbm);
    const unsigned count = due & 1U << METRIC_TABLE_SENT ? count_topics(topics) : 0;
    send(CONTROL_SERVER, "telemetry", metric_table_write_telemetry(storage_boot_count(), clock_now(), due, value, topics, count));
}

/* For the streams. It holds the lock only for the position: the rest does not need it. */
static void measure_fast(uint32_t needed, double out[METRIC_TABLE_METRICS])
{
    float volts;
    motion_status_t motion;
    if (needed & 1U << METRIC_TABLE_VOLTS) out[METRIC_TABLE_VOLTS] = battery_now_read(&volts) == ESP_OK ? volts : NAN;
    if (needed & (1U << METRIC_TABLE_SENT | 1U << METRIC_TABLE_RECEIVED | 1U << METRIC_TABLE_CORRECTIONS_SENT | 1U << METRIC_TABLE_CORRECTIONS_RECEIVED)) measure_network(out);
    motion_read(&motion);
    measure_shafts(&motion, out);
    if (!(needed & ((1U << METRIC_TABLE_VOLTS) - 1))) return;
    lock();
    measure_position(out);
    unlock();
}

static void send_samples(int side, char *json)
{
    lock();
    send(side, "monitor", json);
    unlock();
}

static void expire(int64_t now)
{
    if (!mower_mode_expire(&s_mode, now)) return;
    motion_stop();
    send_event((control_message_event_t){.event = "drive_timeout"});
}

static void drive(void)
{
    const float max = limit(0), manual = limit(CONTROL_MESSAGE_LIMITS - 1);
    const float top = fminf(max > 0 ? max : INFINITY, manual > 0 ? manual : INFINITY);
    const float top_turn = 2 * top / geometry_get()->track_width; /* on the spot, the wheels then run at top */
    motion_drive(fminf(fmaxf(s_mode.forward, -top), top), fminf(fmaxf(s_mode.turn, -top_turn), top_turn), s_mode.blade ? s_blade_rpm : 0);
}

static void fail(fault_t fault)
{
    s_fault = fault;
    mower_mode_fail(&s_mode);
    motion_stop();
    send_event((control_message_event_t){.event = "fault", .code = fault.code, .text = fault.text});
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
        send_event((control_message_event_t){.event = "fault_cleared"});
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

/* The server sends them only once, until it gets "done". So this waits for the flash, and the flash waits for the motors. */
static const char *keep_caster(const control_message_caster_t *c, const char **text)
{
    motion_read(&s_motion);
    if (s_mode.test != MOWER_MODE_NO_TEST || !motors_off()) {
        *text = "A test over USB runs, or the motors are not off yet";
        return "failed";
    }
    const esp_err_t err = c ? storage_caster_edit_set(c->host, c->port, c->mountpoint, c->user, c->password) : storage_caster_edit_clear();
    if (err == ESP_OK) return NULL;
    *text = "The flash does not take the settings";
    return "failed";
}

static control_message_part_t part(bool answers) { return answers ? CONTROL_MESSAGE_ANSWERS : CONTROL_MESSAGE_SILENT; }

static char *write_status(void)
{
    char version[GATEWAY_LINK_VERSION_SIZE];
    const gateway_link_power_t power = gateway_link_power_read();
    control_connection_t wifi = {0};
    if (s_connection[CONTROL_LINK]) s_connection[CONTROL_LINK](&wifi);
    gnss_position_t position;
    gnss_read(&position);
    const control_message_status_t status = {
        .uptime = esp_timer_get_time() / 1000000,
        .reset = system_meter_ioctl_reset(),
        .clock = clock_now() != 0,
        .temperature = s_meter->temperature,
        .load = {s_meter->load[0], s_meter->load[1]},
        .gateway = gateway_link_version_read(version) ? version : NULL,
        .log_level = control_message_level(logbook_level_read()),
        .crash_report = crash_report_exists(),
        .motors = part(s_motion.bus_ready),
        .gnss = part(position.answers),
        .gateway_board = part(power != GATEWAY_LINK_POWER_UNKNOWN),
        .modem = power == GATEWAY_LINK_POWER_UNKNOWN ? CONTROL_MESSAGE_NOT_ASKED : part(power == GATEWAY_LINK_POWER_ON),
        .wifi = s_connection[CONTROL_LINK] ? part(wifi.up) : CONTROL_MESSAGE_NOT_ASKED,
    };
    return control_message_write_status(&status);
}

static char *write_tasks(void)
{
    const unsigned listed = s_meter->count < SYSTEM_METER_TASKS ? s_meter->count : SYSTEM_METER_TASKS;
    control_message_task_t tasks[SYSTEM_METER_TASKS];
    for (unsigned i = 0; i < listed; i++) {
        const system_meter_task_t *t = &s_meter->tasks[i];
        tasks[i] = (control_message_task_t){t->name, t->core, t->priority, t->cpu, t->stack_free};
    }
    return control_message_write_tasks(s_meter->count, tasks, listed);
}

static control_message_heap_t heap(system_meter_memory_t m) { return (control_message_heap_t){m.total, m.free, m.min_free, m.largest}; }

static char *write_memory(void)
{
    const control_message_heap_t internal = heap(s_meter->internal), external = heap(s_meter->external);
    return control_message_write_memory(&internal, &external, s_fill.settings, s_fill.identity);
}

static char *write_network(void)
{
    internet_status_t internet;
    internet_read(&internet);
    corrections_status_t ntrip;
    corrections_read(&ntrip);
    control_connection_t server = {0}, wifi = {0};
    if (s_connection[CONTROL_SERVER]) s_connection[CONTROL_SERVER](&server);
    if (s_connection[CONTROL_LINK]) s_connection[CONTROL_LINK](&wifi);
    const control_message_network_t network = {
        .lte = {true, internet.online, internet.seconds, internet.error},
        .server = {s_connection[CONTROL_SERVER] != NULL, server.up, server.seconds, server.error},
        .ntrip = {ntrip.known, ntrip.up, ntrip.seconds, ntrip.error},
        .wifi = {.known = s_connection[CONTROL_LINK] != NULL, .up = wifi.up},
        .signal_dbm = internet.signal_dbm,
        .clients = wifi.clients,
        .link = s_send[CONTROL_LINK] != NULL,
    };
    return control_message_write_network(&network);
}

static const char *tell(char *(*write)(void), const char **text, control_message_result_t *result)
{
    if (s_meter) result->json = write();
    if (result->json) return NULL;
    *text = "Not enough memory";
    return "failed";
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

static bool may_run_during_update(control_message_kind_t kind)
{
    switch (kind) {
    case CONTROL_MESSAGE_STOP:
    case CONTROL_MESSAGE_STATUS:
    case CONTROL_MESSAGE_TASKS:
    case CONTROL_MESSAGE_MEMORY:
    case CONTROL_MESSAGE_NETWORK:
    case CONTROL_MESSAGE_MONITOR_START:
    case CONTROL_MESSAGE_MONITOR_STOP: return true;
    default: return false;
    }
}

static const char *start_stream(control_side_t side, const control_message_command_t *c, const char **text)
{
    control_connection_t server = {0};
    if (s_connection[CONTROL_SERVER]) s_connection[CONTROL_SERVER](&server);
    return monitor_task_start(side, &(stream_table_request_t){c->session, c->data, c->rate, c->hold}, server.count, text);
}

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
    case CONTROL_MESSAGE_NTRIP_SET: return keep_caster(c->caster, text);
    case CONTROL_MESSAGE_NTRIP_CLEAR: return keep_caster(NULL, text);
    case CONTROL_MESSAGE_STATUS: return tell(write_status, text, result);
    case CONTROL_MESSAGE_TASKS: return tell(write_tasks, text, result);
    case CONTROL_MESSAGE_MEMORY: return tell(write_memory, text, result);
    case CONTROL_MESSAGE_NETWORK: return tell(write_network, text, result);
    case CONTROL_MESSAGE_GEOMETRY: return tell(control_message_write_geometry, text, result);
    case CONTROL_MESSAGE_LOG_LEVEL:
        logbook_level_set(c->level, c->seconds);
        result->json = control_message_write_level(c->level, c->seconds);
        return NULL;
    case CONTROL_MESSAGE_MONITOR_START: return start_stream(side, c, text);
    case CONTROL_MESSAGE_MONITOR_STOP: monitor_task_stop(side, c->session[0] ? c->session : NULL); return NULL;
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
        control_message_free_command(&command);
        return;
    }
    /* Control does not notice that a closed side is gone. The sender repeats what got no answer. */
    if (!s_send[side] && command.kind != CONTROL_MESSAGE_STOP) {
        control_message_free_command(&command);
        return;
    }
    const char *text = NULL;
    control_message_result_t result = {0};
    const char *error = refuse(side, &command);
    if (!error) error = obey(side, &command, &text, &result);
    control_message_free_command(&command);
    const bool only_read = result.json && command.kind != CONTROL_MESSAGE_LOG_LEVEL;
    if (strcmp(command.cmd, "monitor_start") == 0) result.json = control_message_write_budget(STREAM_TABLE_BUDGET, monitor_task_used()); /* also with an error */
    char *ack = control_message_write_ack(&command, error, text, result, clock_now());
    free(result.json);
    /* A repeated question gets a new answer. To keep up to 3 KB for each one would fill the memory. */
    if (only_read) {
        if (ack && s_send[side]) s_send[side]("cmd/ack", ack);
        free(ack);
        return;
    }
    answer(side, command.id, ack);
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

static void measure(void)
{
    static int64_t next;
    if (esp_timer_get_time() < next) return;
    next = esp_timer_get_time() + MEASURE_US;
    system_meter_t *now = system_meter_read();
    if (!now) return;
    const storage_fill_t fill = storage_fill_read();
    lock();
    s_fill = fill;
    system_meter_t *old = s_meter;
    s_meter = now;
    unlock();
    free(old);
}

static void run(void *arg)
{
    TickType_t wake = xTaskGetTickCount();
    for (unsigned tick = 0;; tick++) {
        lock();
        motion_read(&s_motion);
        internet_motors_set(!motors_off());
        battery_last_read(&s_battery);
        follow_position();
        follow_fix(esp_timer_get_time());
        watch();
        expire(esp_timer_get_time());
        if (s_mode.moving) drive();
        const bool restart = restart_is_due();
        save_limits();
        follow_update();
        send_changes();
        if (tick % TICKS_PER_TELEMETRY == 0) tell_link();
        if (tick % TICKS_PER_SECOND == 0) tell_server();
        control_wake_t wake_side[CONTROL_SIDES];
        memcpy(wake_side, s_wake, sizeof wake_side);
        unlock();
        if (restart) esp_restart();
        for (int side = 0; side < CONTROL_SIDES; side++) if (wake_side[side]) wake_side[side]();
        measure();
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS))) wake = xTaskGetTickCount();
    }
}

esp_err_t control_start_init(unsigned priority, uint32_t stack_size, unsigned monitor_priority, uint32_t monitor_stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = certificate_init(); /* first: it can make a key, and the battery then uses the ADC for good */
    if (err == ESP_OK) err = motion_init();
    if (err == ESP_OK) err = battery_last_init();
    if (err == ESP_OK) err = battery_now_init();
    if (err == ESP_OK) err = gnss_init();
    if (err == ESP_OK) err = geometry_init();
    if (err == ESP_OK) err = internet_motors_init();
    if (err == ESP_OK) err = storage_settings_init();
    if (err == ESP_OK) err = storage_edit_init();
    if (err == ESP_OK) err = storage_list_init();
    if (err == ESP_OK) err = storage_boot_init();
    if (err == ESP_OK) err = storage_fill_init();
    if (err == ESP_OK) err = storage_caster_edit_init();
    if (err == ESP_OK) err = gateway_link_power_init();
    if (err == ESP_OK) err = gateway_link_version_init();
    if (err == ESP_OK) err = certificate_edit_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = corrections_init();
    if (err == ESP_OK) err = logbook_level_init();
    if (err == ESP_OK) err = crash_report_init();
    if (err == ESP_OK) err = internet_clock_init();
    if (err == ESP_OK) err = update_init();
    if (err == ESP_OK) err = monitor_task_open(monitor_priority, monitor_stack_size, measure_fast, clock_now, send_samples);
    if (err != ESP_OK) return err;
    if (!s_mutex) s_mutex = xSemaphoreCreateMutex();
    if (!s_remembered) s_remembered = calloc(REMEMBERED, sizeof *s_remembered);
    if (!s_mutex || !s_remembered) return ESP_ERR_NO_MEM;
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) s_new_limit[i] = -1;
    update_read(&s_update);
    if (s_update.id[0]) answer_update((control_message_result_t){.accepted = true}); /* the server can send the command again */
    s_shown = show();
    if (!s_waiting) {
        s_waiting = kept_text_init(s_event_memory, sizeof s_event_memory);
        send_event((control_message_event_t){.event = "boot", .firmware = esp_app_get_description()->version, .reason = system_meter_ioctl_reset()});
    }
    measure();
    return xTaskCreate(run, "control", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t control_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

esp_err_t control_receive_init(void) { return control_init(); }

esp_err_t control_connection_init(void) { return control_init(); }

esp_err_t control_catalogue_init(void) { return control_init(); }

esp_err_t control_event_init(void) { return control_init(); }

char *control_event_read(uint32_t *number)
{
    lock();
    *number = s_waiting->first;
    const size_t size = kept_text_read(s_waiting, *number, NULL, 0);
    char *json = size ? calloc(1, size + 1) : NULL;
    if (json) kept_text_read(s_waiting, *number, json, size);
    unlock();
    return json;
}

void control_event_remove(uint32_t number)
{
    lock();
    kept_text_remove(s_waiting, number);
    unlock();
}

const char *control_catalogue_part(unsigned n) { return metric_table_part(n); }

char *control_catalogue_write(unsigned n) { return metric_table_write_part(n); }

void control_connection_watch(control_side_t side, control_connection_read_t read)
{
    lock();
    s_connection[side] = read;
    unlock();
}

void control_open(control_side_t side, control_send_t send_message, control_wake_t wake)
{
    lock();
    s_send[side] = send_message;
    s_wake[side] = wake;
    if (side == CONTROL_SERVER) {
        s_second = 0;
        memset(s_told, 0, sizeof s_told); /* the last telemetry can be lost with the connection */
    }
    monitor_task_stop(side, NULL);
    send_state(side);
    unlock();
}

void control_close(control_side_t side)
{
    lock();
    s_send[side] = NULL;
    s_wake[side] = NULL;
    if (mower_mode_lose(&s_mode, side, side == CONTROL_SERVER)) motion_stop();
    if (side == CONTROL_LINK) certificate_edit_drop(&s_new_cert);
    monitor_task_stop(side, NULL);
    unlock();
}

/* The phone and the mower do not have the same clock, and nothing on the direct link comes late in a burst. */
static bool is_fresh(control_side_t side, double time)
{
    if (side == CONTROL_LINK) return true;
    const double now = clock_now();
    return now && time && fabs(now - time) <= SETPOINT_AGE_S;
}

static void receive_setpoint(control_side_t side, const char *json)
{
    control_message_setpoint_t p;
    const int64_t now = esp_timer_get_time();
    expire(now);
    if (!s_send[side] || !control_message_read_setpoint(json, &p) || !is_fresh(side, p.time)) return;
    if (mower_mode_steer(&s_mode, side, p.seq, p.forward, p.turn, now)) drive();
}

void control_receive_message(control_side_t side, const char *type, const char *json)
{
    lock();
    if (strcmp(type, "cmd") == 0) {
        receive_command(side, json);
        send_changes();
    } else if (strcmp(type, "drive") == 0) {
        receive_setpoint(side, json);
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
