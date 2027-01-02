#include <inttypes.h>
#include <stdio.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "motion_control_bus.h"
#include "motion_report.h"

#define MINUTE_US 60000000
#define RECORDS_PER_MINUTE 10
#define LINE 201 /* the log for the server cuts a longer text */
#define ANSWERS 80

static const char *TAG = "bus";
static const char *const s_name[MOTION_CONTROL_BUS_PARTS] = {"hub", "PWM", "left", "right", "blade"};

static motion_report_around_t s_last, s_before; /* s_before: when the failure s_seen began */
static motion_control_bus_count_t s_minute;     /* the counters when the minute began */
static int64_t s_minute_us;
static unsigned s_seen, s_number, s_records, s_skipped;

static void write_answers(char *out, const int32_t *us)
{
    size_t at = 0;
    for (int i = 0; i < MOTION_CONTROL_BUS_PARTS && at < ANSWERS; i++) {
        at += snprintf(out + at, ANSWERS - at, us[i] < 0 ? "%s%s never" : "%s%s %.1f", i ? ", " : "", s_name[i], us[i] / 1000.0);
    }
}

static void write_record(const motion_control_bus_failure_t *f, const motion_report_around_t *before)
{
    static const char *const state[] = {"silent", "kept", "RESTARTED", "unclear"};
    char line[LINE], answers[ANSWERS], off[40] = "";
    write_answers(answers, f->answer_us);
    snprintf(line, sizeof line, "failure %u: %s, %s, %s, %.2f ms, SDA %d, SCL %d. hub %s 0x%02x, PWM %s 0x%02x. ms to answer: %s", f->number, s_name[f->part],
             f->writing ? "write" : "read", esp_err_to_name(f->err), f->us / 1000.0, f->sda, f->scl, state[f->hub_state], f->hub, state[f->pwm_state], f->pwm, answers);
    ESP_LOGW(TAG, "%s", line);
    if (f->off_us >= 0) snprintf(off, sizeof off, ", motors off after %.1f ms", f->off_us / 1000.0);
    snprintf(line, sizeof line, "failure %u: %s after %.1f ms%s. before: motors %.0f %.0f %.0f %%, change %.0f %%, %.2f V, LTE %s for %" PRIu32 " s, %d dBm", f->number, f->gave_up ? "gave up" : "went on",
             f->lasted_us / 1000.0, off, f->duty[0], f->duty[1], f->duty[2], f->duty_change, before->volts, before->online ? "online" : "offline", before->seconds, before->signal_dbm);
    ESP_LOGW(TAG, "%s", line);
}

static void write_counters(char *out, size_t size, const char *head, const motion_control_bus_count_t *now, const motion_control_bus_count_t *from)
{
    size_t at = snprintf(out, size, "%s", head);
    for (int i = 0; i < MOTION_CONTROL_BUS_PARTS && at < size; i++) {
        at += snprintf(out + at, size - at, "%s%s %u/%u", i ? ", " : "", s_name[i], now->messages[i] - from->messages[i], now->failed[i] - from->failed[i]);
    }
    if (at < size) snprintf(out + at, size - at, ". too far apart %u, failures %u", now->apart - from->apart, now->failures - from->failures);
}

static void end_minute(const motion_control_bus_count_t *now)
{
    bool tell = now->powered != s_minute.powered;
    for (int i = 0; i < MOTION_CONTROL_BUS_PARTS; i++) tell = tell || now->failed[i] != s_minute.failed[i];
    if (tell) {
        char line[LINE];
        write_counters(line, sizeof line, "minute, messages/failed: ", now, &s_minute);
        ESP_LOGW(TAG, "%s, %u without a record", line, s_skipped);
    }
    s_minute = *now;
    s_records = s_skipped = 0;
}

esp_err_t motion_report_init(void) { return ESP_OK; }

void motion_report_step(const motion_report_around_t *now)
{
    motion_control_bus_failure_t failure;
    while (motion_control_bus_next(&failure)) {
        s_skipped += failure.number - s_number - 1;
        s_number = failure.number;
        if (s_records == RECORDS_PER_MINUTE) {
            s_skipped++;
            continue;
        }
        s_records++;
        write_record(&failure, failure.number <= s_seen ? &s_before : &s_last);
    }
    motion_control_bus_count_t count;
    motion_control_bus_read(&count);
    if (count.failures != s_seen) s_before = s_last;
    s_seen = count.failures;
    s_last = *now;
    const int64_t time = esp_timer_get_time();
    if (time - s_minute_us < MINUTE_US) return;
    s_minute_us = time;
    end_minute(&count);
}

void motion_report_write(char *out, size_t size)
{
    static const motion_control_bus_count_t start;
    motion_control_bus_count_t count;
    motion_control_bus_read(&count);
    write_counters(out, size, "messages/failed since the start: ", &count, &start);
}
