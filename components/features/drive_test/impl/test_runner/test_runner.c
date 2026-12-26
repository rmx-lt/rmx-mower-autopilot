#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "battery.h"
#include "button_driver.h"
#include "console_driver.h"
#include "control_borrow.h"
#include "control_local.h"
#include "corrections.h"
#include "drive_test.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "gateway_link_radio.h"
#include "gateway_link_version.h"
#include "internet.h"
#include "internet_clock.h"
#include "logbook_count.h"
#include "modem_test.h"
#include "motion.h"
#include "motion_duty.h"
#include "motion_report.h"
#include "motion_silence.h"
#include "server_link.h"
#include "storage_edit.h"
#include "storage_list.h"
#include "storage_log.h"
#include "storage_password_edit.h"
#include "storage_settings.h"
#include "test_command.h"
#include "test_sequence.h"

#define TICK_MS 20
#define TICKS_PER_ROW 2
#define TICKS_PER_BATTERY 5
#define TICKS_PER_PRINT 25
#define MAX_ROWS 6000 /* 240 s */
#define MEMORY_LEFT 80000 /* for the Wi-Fi and a new connection */
#define MAX_STEPS 40
#define RECORD_MAGIC 0x4D4F5738 /* change it with the layout of the record */
#define COUNTDOWN_US 5000000
#define BUTTON_STOP_US 40000
/* Opening the serial port can pull the button's pin low. Only a press of this length, then released, starts a run. */
#define BUTTON_MIN_US 1000000
#define BUTTON_MAX_US 4000000
#define MODEM_OFF_MS 3000 /* wiki Mower-Gateway-SIM7600 */

typedef struct {
    uint32_t ms;
    uint8_t step;
    uint8_t fault;
    int16_t duty[MOTION_SHAFTS];   /* 0.01 % */
    int16_t speed[MOTION_SHAFTS];  /* 0.01 turns per second */
    int16_t target[MOTION_BLADE];  /* 0.01 turns per second */
    int32_t turns[MOTION_SHAFTS];  /* 0.01 turns since the start of the run */
    uint16_t mv;
} row_t;

typedef struct {
    test_step_t step;
    float mean[MOTION_SHAFTS];
    float target[MOTION_SHAFTS];
    float min_volts;
    bool done;
    bool pass;
} result_t;

typedef struct {
    uint32_t magic;
    char name[16];
    char version[32];
    float start_volts;
    float start_level;
    uint32_t steps;
    uint32_t rows;
    uint32_t read_errors;
    float cycle_max_ms;
    float round_max_ms;
    float setting[SETTING_COUNT]; /* at the start, so that the record explains itself */
    result_t result[MAX_STEPS];
} record_t;

typedef enum { IDLE, COUNTDOWN, RUNNING, MODEM } state_t;

static TaskHandle_t s_task;
static state_t s_state;
static record_t s_record;
static row_t *s_rows; /* only during a run */
static uint32_t s_max_rows;
static battery_status_t s_battery;
static motion_status_t s_motion;
static bool s_show_outputs;

static const test_sequence_t *s_next; /* what the countdown starts */
static test_step_t s_typed_step[2];
static test_sequence_t s_typed = {.steps = s_typed_step, .count = 2};

static int64_t s_start_us, s_step_us, s_pressed_us;
static bool s_press_used; /* this press already stopped a run */
static unsigned s_step, s_tick;
static double s_start_turns[MOTION_SHAFTS];
static unsigned s_start_errors;
static double s_sum[MOTION_SHAFTS], s_sum_target[MOTION_SHAFTS];
static unsigned s_samples;

static const char *fault_name(motion_fault_t fault)
{
    static const char *const name[] = {"none", "motor_stall: left wheel", "motor_stall: right wheel", "blade_stall", "i2c"};
    return name[fault];
}

static int16_t hundredths(double v) { return (int16_t)lround(fmin(fmax(v * 100, INT16_MIN), INT16_MAX)); }

static uint32_t step_ms(const test_step_t *step)
{
    return step->ms ? step->ms : (uint32_t)(storage_settings_get(SETTING_LONG_RUN) * 1000);
}

static void print_result(unsigned i, const result_t *r)
{
    printf("step %u: %s %.0f %.0f blade %.0f, %" PRIu32 " ms: %s, turns/s left %.1f right %.1f blade %.1f", i + 1,
           r->step.kind == TEST_STEP_DUTY ? "duty" : "speed", r->step.a, r->step.b, r->step.blade, step_ms(&r->step),
           !r->done ? "NOT DONE" : r->pass ? "pass" : "FAIL", r->mean[0], r->mean[1], r->mean[2]);
    if (r->step.kind == TEST_STEP_SPEED) printf(", target %.1f %.1f %.1f", r->target[0], r->target[1], r->target[2]);
    printf(", battery min %.2f V\n", r->min_volts);
}

static void begin_step(int64_t now)
{
    s_step_us = now;
    s_samples = 0;
    memset(s_sum, 0, sizeof s_sum);
    memset(s_sum_target, 0, sizeof s_sum_target);
    s_record.result[s_step].min_volts = s_battery.volts;
}

/* Memory for the rows of this run only. The Wi-Fi and the encrypted link need the rest. */
static bool get_rows(const test_sequence_t *sequence)
{
    uint32_t ms = 0;
    for (unsigned i = 0; i < sequence->count; i++) ms += step_ms(&sequence->steps[i]);
    s_max_rows = ms / (TICK_MS * TICKS_PER_ROW) + sequence->count + 1;
    if (s_max_rows > MAX_ROWS) s_max_rows = MAX_ROWS;
    s_rows = malloc(s_max_rows * sizeof *s_rows);
    if (s_rows && esp_get_free_heap_size() >= MEMORY_LEFT) return true;
    free(s_rows);
    s_rows = NULL;
    printf("FAIL: not enough memory for the record. Close the link and try again\n");
    return false;
}

static bool begin(const test_sequence_t *sequence)
{
    motion_stop(); /* clears an old fault */
    vTaskDelay(pdMS_TO_TICKS(600)); /* the motor side can need a new setup */
    motion_read(&s_motion);
    if (!s_motion.bus_ready) {
        printf("FAIL: the motor side does not answer on I2C (hub, PWM board or an encoder)\n");
        return false;
    }
    if (!get_rows(sequence)) return false;
    memset(&s_record, 0, sizeof s_record);
    s_record.magic = RECORD_MAGIC;
    s_record.steps = sequence->count;
    s_record.start_volts = s_battery.volts;
    s_record.start_level = s_battery.level;
    for (int i = 0; i < SETTING_COUNT; i++) s_record.setting[i] = storage_settings_get(i);
    memcpy(s_start_turns, s_motion.turns, sizeof s_start_turns);
    s_start_errors = s_motion.read_errors;
    strlcpy(s_record.name, sequence->name, sizeof s_record.name);
    strlcpy(s_record.version, esp_app_get_description()->version, sizeof s_record.version);
    for (unsigned i = 0; i < sequence->count; i++) s_record.result[i].step = sequence->steps[i];
    s_step = 0;
    s_tick = 0;
    s_start_us = esp_timer_get_time();
    begin_step(s_start_us);
    s_state = RUNNING;
    printf("run %s: %u steps, battery %.2f V\n", sequence->name, sequence->count, s_battery.volts);
    return true;
}

static bool take(void)
{
    const bool taken = control_borrow_take();
    if (!taken) printf("busy. The mower is driven over the link, or an update runs. Type stop first\n");
    return taken;
}

static void rest(void)
{
    s_state = IDLE;
    control_borrow_release();
}

static void finish(const char *why)
{
    motion_read(&s_motion);
    s_record.read_errors = s_motion.read_errors - s_start_errors;
    s_record.cycle_max_ms = s_motion.cycle_max_ms;
    s_record.round_max_ms = s_motion.round_max_ms;
    motion_stop();
    s_state = IDLE;
    vTaskDelay(pdMS_TO_TICKS(300)); /* the flash is written only after the motors stopped */
    bool pass = true;
    for (unsigned i = 0; i < s_record.steps; i++) pass = pass && s_record.result[i].done && s_record.result[i].pass;
    const esp_err_t err = storage_log_save(&s_record, sizeof s_record, s_rows, s_record.rows * sizeof *s_rows);
    free(s_rows);
    s_rows = NULL;
    if (err != ESP_OK) printf("the record is not saved: %s\n", esp_err_to_name(err));
    control_borrow_release();
    printf("RESULT %s: %s (%s)\n", s_record.name, pass ? "PASS" : "FAIL", why);
}

static void end_step(void)
{
    result_t *r = &s_record.result[s_step];
    r->done = true;
    r->pass = s_motion.fault == MOTION_OK;
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        r->mean[i] = s_samples ? s_sum[i] / s_samples : 0;
        r->target[i] = s_samples ? s_sum_target[i] / s_samples : 0;
        r->pass = r->pass && test_sequence_judge(s_motion.duty[i], r->target[i], r->mean[i], s_motion.speed[i]);
    }
    print_result(s_step, r);
}

static void add_row(int64_t now)
{
    if (s_record.rows == s_max_rows) return;
    row_t *row = &s_rows[s_record.rows++];
    *row = (row_t){.ms = (now - s_start_us) / 1000, .step = s_step + 1, .fault = s_motion.fault, .mv = s_battery.volts * 1000};
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        row->duty[i] = hundredths(s_motion.duty[i]);
        row->speed[i] = hundredths(s_motion.speed[i]);
        row->turns[i] = (int32_t)lround((s_motion.turns[i] - s_start_turns[i]) * 100);
    }
    for (int i = 0; i < MOTION_BLADE; i++) row->target[i] = hundredths(s_motion.target[i]);
}

static void send(const test_step_t *step)
{
    if (step->kind == TEST_STEP_DUTY) motion_duty_set(step->a, step->b, step->blade);
    else motion_drive(step->a / 100 * s_motion.top_speed, step->b / 100 * s_motion.top_turn_rate, step->blade);
}

static void run_tick(int64_t now)
{
    result_t *r = &s_record.result[s_step];
    if (!control_local_held()) {
        finish("stopped over the link");
        return;
    }
    motion_read(&s_motion);
    const int64_t in_step_ms = (now - s_step_us) / 1000;
    if (s_battery.volts < r->min_volts) r->min_volts = s_battery.volts;
    if (in_step_ms * 2 >= step_ms(&r->step)) {
        for (int i = 0; i < MOTION_SHAFTS; i++) {
            s_sum[i] += s_motion.speed[i];
            s_sum_target[i] += s_motion.target[i];
        }
        s_samples++;
    }
    if (s_tick % TICKS_PER_ROW == 0) add_row(now);
    if (s_tick % TICKS_PER_PRINT == 0) {
        printf("%6.1f s  duty %4.0f %4.0f %4.0f  turns/s %6.1f %6.1f %6.1f  %.2f V\n", (now - s_start_us) * 1e-6, s_motion.duty[0],
               s_motion.duty[1], s_motion.duty[2], s_motion.speed[0], s_motion.speed[1], s_motion.speed[2], s_battery.volts);
    }
    s_tick++;
    if (s_motion.fault != MOTION_OK) {
        end_step();
        finish(fault_name(s_motion.fault));
        return;
    }
    if (in_step_ms >= step_ms(&r->step)) {
        end_step();
        if (++s_step == s_record.steps) {
            finish("all steps done");
            return;
        }
        begin_step(now);
    }
    send(&s_record.result[s_step].step);
}

static const test_sequence_t *find(const char *name, unsigned *index)
{
    const test_sequence_t *sequence;
    for (*index = 0; (sequence = test_sequence_get(*index)); (*index)++) {
        if (strcmp(sequence->name, name) == 0) return sequence;
    }
    printf("no sequence %s. Type help\n", name);
    return NULL;
}

static void print_help(void)
{
    printf("run <sequence>\n");
    const test_sequence_t *sequence;
    for (unsigned i = 0; (sequence = test_sequence_get(i)); i++) printf("  %-12s %s\n", sequence->name, sequence->about);
    printf("stop                                     also the button\n"
           "status\n"
           "position                                 status without the rest, with the place: do not publish it\n"
           "log                                      the last record as CSV\n"
           "duty <left %%> <right %%> <blade %%> <s>\n"
           "drive <m/s> <rad/s> <blade RPM> <s>      positive turn = left\n"
           "button <sequence>                        what the BOOT button starts: hold it 1 to 4 s, it runs 5 s later\n"
           "settings\n"
           "set <name> <value>\n"
           "wifi <password>                          of the mower's own network, 12 to 63 characters without spaces\n"
           "modem                                    test the gateway board and the modem, 1 to 4 minutes. Driving still works\n"
           "outputs <on|off>                         show the motor outputs at each start, stop and change of direction\n"
           "internet <radio_off|radio_on|modem_off>  break the internet connection, to test its repair\n"
           "bus                                      the messages and the failed messages of each part on the I2C bus\n"
           "silence <s>                              the I2C bus does not answer for up to 2 s, also during a run\n"
           "crash                                    crash the firmware, to test the crash report. Only while no motor runs\n");
}

/* The status is without the place, because people copy it into public issues. */
static void print_position(bool place)
{
    static const char *const fix[] = {"none", "single", "dgps", "rtk_float", "rtk_fixed"};
    gnss_position_t p;
    gnss_read(&p);
    if (!p.answers) {
        printf("position: the GNSS module does not answer\n");
        return;
    }
    if (place && p.fix != GNSS_FIX_NONE) printf("latitude %.8f, longitude %.8f, height %.3f m\n", p.latitude, p.longitude, p.height);
    printf("position: %s, %u satellites", fix[p.fix], p.satellites);
    if (p.fix != GNSS_FIX_NONE) printf(", accuracy %.3f m, speed %.2f m/s", p.accuracy, p.speed);
    if (!isnan(p.direction)) printf(", direction %.1f degrees", p.direction);
    if (!isnan(p.correction_age)) printf(", corrections %.1f s old", p.correction_age);
    printf("\n");
}

static void print_status(void)
{
    motion_read(&s_motion);
    const test_sequence_t *button = test_sequence_get((unsigned)storage_settings_get(SETTING_BUTTON_SEQUENCE));
    printf("firmware %s\nmotor side: %s, fault: %s, read errors %u, longest cycle %.1f ms, longest round %.1f ms\n", esp_app_get_description()->version,
           s_motion.bus_ready ? "ready" : "NO ANSWER", fault_name(s_motion.fault), s_motion.read_errors, s_motion.cycle_max_ms, s_motion.round_max_ms);
    printf("shaft turns: left %.2f, right %.2f, blade %.2f\n", s_motion.turns[0], s_motion.turns[1], s_motion.turns[2]);
    printf("top speed %.2f m/s, top turn rate %.2f rad/s\n", s_motion.top_speed, s_motion.top_turn_rate);
    printf("battery %.2f V, level %.0f %%\nbutton: %s\n", s_battery.average, s_battery.level, button ? button->name : "none");
    print_position(false);
    static const char *const power[] = {"not known", "off", "on"};
    char version[GATEWAY_LINK_VERSION_SIZE];
    printf("gateway board: %s, modem: %s\n", gateway_link_version_read(version) ? version : "version unknown", power[gateway_link_power_read()]);
    internet_status_t internet;
    internet_read(&internet);
    printf("internet: %s for %" PRIu32 " s", internet.online ? "online" : "offline", internet.seconds);
    if (internet.error) printf(", %s", internet.error);
    if (internet.signal_dbm) printf(", signal %d dBm", internet.signal_dbm);
    server_link_status_t server;
    server_link_read(&server);
    printf("\nserver: %s for %" PRIu32 " s", server.online ? "online" : "offline", server.seconds);
    if (server.error) printf(", %s", server.error);
    const logbook_count_t lines = logbook_count_read();
    printf("\nlog: %u lines wait for the server, %u lost", lines.waiting, lines.lost);
    double now;
    if (internet_clock_read(&now)) {
        char text[24];
        const time_t seconds = now;
        strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", gmtime(&seconds));
        printf("\ntime: %s.%03d UTC\n", text, (int)((now - seconds) * 1000));
    } else {
        printf("\ntime: not known\n");
    }
    corrections_status_t corrections;
    corrections_read(&corrections);
    if (!corrections.known) {
        printf("corrections: no login of an NTRIP server\n");
        return;
    }
    printf("corrections: %s for %" PRIu32 " s", corrections.up ? "on" : "off", corrections.seconds);
    printf(corrections.error ? ", %s\n" : "\n", corrections.error);
}

static void print_settings(void)
{
    for (int i = 0; i < SETTING_COUNT; i++) {
        const storage_list_item_t item = storage_list_item(i);
        printf("%-15s %g   (%g to %g)\n", item.name, storage_settings_get(i), item.min, item.max);
    }
}

static void change(const char *name, float value)
{
    for (int i = 0; i < SETTING_COUNT; i++) {
        if (strcmp(storage_list_item(i).name, name) != 0) continue;
        const esp_err_t err = storage_edit_set(i, value);
        if (err == ESP_OK) printf("%s = %g\n", name, storage_settings_get(i));
        else printf("not changed: %s\n", err == ESP_ERR_INVALID_ARG ? "out of range, type settings" : esp_err_to_name(err));
        return;
    }
    printf("no setting %s. Type settings\n", name);
}

static void set_password(const char *password)
{
    const esp_err_t err = storage_password_edit_set(password);
    if (err == ESP_OK) printf("the password is saved. Restart the mower to use it\n");
    else printf("not changed: %s\n", err == ESP_ERR_INVALID_ARG ? "the password must have 12 to 63 characters" : esp_err_to_name(err));
}

static void print_log(void)
{
    static record_t record;
    if (storage_log_load(0, &record, sizeof record) != ESP_OK || record.magic != RECORD_MAGIC || record.steps > MAX_STEPS ||
        record.rows > MAX_ROWS) {
        printf("no record\n");
        return;
    }
    printf("# LOG %s, firmware %s, start %.2f V, level %.0f %%\n", record.name, record.version, record.start_volts, record.start_level);
    printf("# read errors %" PRIu32 ", longest cycle %.1f ms, longest round %.1f ms\n", record.read_errors, record.cycle_max_ms, record.round_max_ms);
    for (int i = 0; i < SETTING_COUNT; i++) printf("# set %s=%g\n", storage_list_item(i).name, record.setting[i]);
    for (unsigned i = 0; i < record.steps; i++) {
        printf("# ");
        print_result(i, &record.result[i]);
    }
    printf("ms,step,fault,duty_left,duty_right,duty_blade,speed_left,speed_right,speed_blade,target_left,target_right,volts,turns_left,turns_right,turns_blade\n");
    for (uint32_t i = 0; i < record.rows; i++) {
        row_t r;
        if (storage_log_load(sizeof record + i * sizeof r, &r, sizeof r) != ESP_OK) break;
        printf("%" PRIu32 ",%u,%u,%.1f,%.1f,%.1f,%.2f,%.2f,%.2f,%.2f,%.2f,%.3f,%.2f,%.2f,%.2f\n", r.ms, r.step, r.fault, r.duty[0] / 100.0,
               r.duty[1] / 100.0, r.duty[2] / 100.0, r.speed[0] / 100.0, r.speed[1] / 100.0, r.speed[2] / 100.0, r.target[0] / 100.0,
               r.target[1] / 100.0, r.mv / 1000.0, r.turns[0] / 100.0, r.turns[1] / 100.0, r.turns[2] / 100.0);
        if (i % 16 == 0) vTaskDelay(1);
    }
    printf("# END\n");
}

static void run_typed(const test_command_t *c)
{
    const float seconds = c->value[3];
    if (!(seconds >= 0.1f && seconds <= 200)) {
        printf("the time must be 0.1 to 200 s\n");
        return;
    }
    const bool duty = c->kind == TEST_COMMAND_DUTY;
    motion_read(&s_motion);
    if (!duty && !(s_motion.top_speed > 0)) return;
    s_typed.name = duty ? "duty" : "drive";
    s_typed_step[0] = (test_step_t){.kind = duty ? TEST_STEP_DUTY : TEST_STEP_SPEED,
                                    .a = duty ? c->value[0] : c->value[0] / s_motion.top_speed * 100,
                                    .b = duty ? c->value[1] : c->value[1] / s_motion.top_turn_rate * 100,
                                    .blade = c->value[2],
                                    .ms = seconds * 1000};
    s_typed_step[1] = (test_step_t){.kind = TEST_STEP_DUTY, .ms = 2000};
    begin(&s_typed);
}

static void stop(void)
{
    control_local_stop();
    if (s_state == RUNNING) {
        finish("stopped");
        return;
    }
    if (s_state == MODEM) modem_test_stop();
    printf("stopped\n");
    rest();
}

static void break_internet(const char *how)
{
    if (strcmp(how, "radio_off") == 0) gateway_link_radio_set(false);
    else if (strcmp(how, "radio_on") == 0) gateway_link_radio_set(true);
    else if (strcmp(how, "modem_off") == 0) gateway_link_power_key_press(MODEM_OFF_MS);
    else {
        printf("not understood. Type help\n");
        return;
    }
    printf("done\n");
}

static int direction(float duty) { return (duty > 0) - (duty < 0); }

/* The outputs that the firmware commands, also when the motors have no power. */
static void show_outputs(bool always)
{
    static motion_status_t shown;
    motion_status_t now;
    motion_read(&now);
    bool changed = always;
    for (int i = 0; i < MOTION_SHAFTS; i++) changed = changed || direction(now.duty[i]) != direction(shown.duty[i]);
    if (!changed) return;
    shown = now;
    printf("outputs: left %.1f, right %.1f, blade %.1f\n", now.duty[0], now.duty[1], now.duty[2]);
}

static void switch_outputs(const char *how)
{
    s_show_outputs = strcmp(how, "on") == 0;
    if (s_show_outputs) show_outputs(true);
    else printf(strcmp(how, "off") == 0 ? "done\n" : "not understood. Type help\n");
}

/* The name of this function is in the crash report, so it must stay one. */
static void __attribute__((noinline)) crash_on_command(void)
{
    motion_status_t motion;
    motion_read(&motion);
    for (int i = 0; i < MOTION_SHAFTS; i++) {
        if (motion.duty[i] == 0) continue;
        printf("busy. A motor runs\n");
        return;
    }
    printf("crash\n");
    vTaskDelay(pdMS_TO_TICKS(200)); /* the text leaves the board */
    esp_system_abort("the command crash over USB");
}

static void print_bus(void)
{
    char text[200];
    motion_report_write(text, sizeof text);
    printf("%s\n", text);
}

static void report_bus(void)
{
    internet_status_t internet;
    internet_read(&internet);
    motion_report_step(&(motion_report_around_t){
        .volts = s_battery.volts, .signal_dbm = internet.signal_dbm, .online = internet.online, .seconds = internet.seconds});
}

static void obey(const char *line)
{
    const test_command_t c = test_command_parse(line);
    unsigned index;
    const test_sequence_t *sequence;
    if (c.kind == TEST_COMMAND_STOP) {
        stop();
        return;
    }
    if (c.kind == TEST_COMMAND_SILENCE) {
        if (motion_silence_start(c.value[0]) == ESP_OK) printf("the I2C bus is silent for %g s\n", c.value[0]);
        else printf("the time must be above 0 and at most 2 s\n");
        return;
    }
    if (s_state != IDLE) {
        printf("busy. Type stop first\n");
        return;
    }
    /* These move the motors, write the flash, or keep this task busy for seconds, as log does. */
    const bool alone = c.kind == TEST_COMMAND_RUN || c.kind == TEST_COMMAND_DUTY || c.kind == TEST_COMMAND_DRIVE ||
                       c.kind == TEST_COMMAND_SET || c.kind == TEST_COMMAND_BUTTON || c.kind == TEST_COMMAND_WIFI ||
                       c.kind == TEST_COMMAND_LOG || c.kind == TEST_COMMAND_CRASH;
    if (alone && !take()) return;
    switch (c.kind) {
    case TEST_COMMAND_HELP: print_help(); break;
    case TEST_COMMAND_STATUS: print_status(); break;
    case TEST_COMMAND_POSITION: print_position(true); break;
    case TEST_COMMAND_SETTINGS: print_settings(); break;
    case TEST_COMMAND_LOG: print_log(); break;
    case TEST_COMMAND_SET: change(c.name, c.value[0]); break;
    case TEST_COMMAND_WIFI: set_password(c.name); break;
    case TEST_COMMAND_MODEM:
        s_state = MODEM;
        modem_test_start();
        break;
    case TEST_COMMAND_INTERNET: break_internet(c.name); break;
    case TEST_COMMAND_OUTPUTS: switch_outputs(c.name); break;
    case TEST_COMMAND_CRASH: crash_on_command(); break;
    case TEST_COMMAND_BUS: print_bus(); break;
    case TEST_COMMAND_RUN:
        if ((sequence = find(c.name, &index))) begin(sequence);
        break;
    case TEST_COMMAND_BUTTON:
        if (find(c.name, &index)) change(storage_list_item(SETTING_BUTTON_SEQUENCE).name, index);
        break;
    case TEST_COMMAND_DUTY:
    case TEST_COMMAND_DRIVE: run_typed(&c); break;
    default: printf("not understood. Type help\n"); /* the line can hold the Wi-Fi password */
    }
    if (alone && s_state == IDLE) rest();
}

static void watch_button(int64_t now)
{
    if (button_driver_read()) {
        if (!s_pressed_us) s_pressed_us = now;
        if ((s_state != IDLE || control_local_remote()) && now - s_pressed_us >= BUTTON_STOP_US) {
            stop();
            s_press_used = true;
        }
        return;
    }
    const int64_t held = s_pressed_us && !s_press_used ? now - s_pressed_us : 0;
    s_pressed_us = 0;
    s_press_used = false;
    if (s_state != IDLE || held < BUTTON_MIN_US || held > BUTTON_MAX_US) return;
    s_next = test_sequence_get((unsigned)storage_settings_get(SETTING_BUTTON_SEQUENCE));
    if (!s_next || !take()) return;
    s_state = COUNTDOWN;
    s_start_us = now;
    printf("button: %s starts in 5 s\n", s_next->name);
}

static void run(void *arg)
{
    printf("\nrmx-mower-autopilot %s. Type help\n", esp_app_get_description()->version);
    char line[96];
    TickType_t wake = xTaskGetTickCount();
    for (unsigned tick = 0;; tick++) {
        if (tick % TICKS_PER_BATTERY == 0 && battery_update(s_state == RUNNING || control_local_remote()) != ESP_OK && s_state == IDLE) {
            printf("battery: no reading\n");
        }
        battery_last_read(&s_battery);
        while (console_driver_read(line, sizeof line)) obey(line);
        if (s_show_outputs) show_outputs(false);
        report_bus();
        const int64_t now = esp_timer_get_time();
        watch_button(now);
        if (s_state == RUNNING) {
            run_tick(now);
        } else if (s_state == MODEM) {
            if (!modem_test_continue()) s_state = IDLE;
        } else if (s_state == COUNTDOWN && !control_local_held()) {
            printf("stopped over the link\n");
            rest();
        } else if (s_state == COUNTDOWN && now - s_start_us >= COUNTDOWN_US && !begin(s_next)) {
            rest();
        }
        if (!xTaskDelayUntil(&wake, pdMS_TO_TICKS(TICK_MS))) wake = xTaskGetTickCount();
    }
}

esp_err_t drive_test_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    esp_err_t err = motion_init();
    if (err == ESP_OK) err = motion_duty_init();
    if (err == ESP_OK) err = motion_silence_init();
    if (err == ESP_OK) err = motion_report_init();
    if (err == ESP_OK) err = storage_settings_init();
    if (err == ESP_OK) err = storage_edit_init();
    if (err == ESP_OK) err = storage_list_init();
    if (err == ESP_OK) err = storage_log_init();
    if (err == ESP_OK) err = storage_password_edit_init();
    if (err == ESP_OK) err = corrections_init();
    if (err == ESP_OK) err = battery_init();
    if (err == ESP_OK) err = battery_last_init();
    if (err == ESP_OK) err = control_borrow_init();
    if (err == ESP_OK) err = control_local_init();
    if (err == ESP_OK) err = gnss_init();
    if (err == ESP_OK) err = gateway_link_version_init();
    if (err == ESP_OK) err = gateway_link_power_init();
    if (err == ESP_OK) err = gateway_link_power_key_init();
    if (err == ESP_OK) err = gateway_link_radio_init();
    if (err == ESP_OK) err = internet_init();
    if (err == ESP_OK) err = internet_clock_init();
    if (err == ESP_OK) err = server_link_init();
    if (err == ESP_OK) err = modem_test_init();
    if (err == ESP_OK) err = logbook_count_init();
    if (err == ESP_OK) err = console_driver_open();
    if (err == ESP_OK) err = button_driver_open();
    if (err != ESP_OK) return err;
    return xTaskCreate(run, "test", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}
