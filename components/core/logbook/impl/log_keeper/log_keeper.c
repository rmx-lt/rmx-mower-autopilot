#include <stdarg.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "internet_clock.h"
#include "kept_text.h"
#include "log_filter.h"
#include "logbook_count.h"
#include "logbook_level.h"
#include "logbook_secret.h"
#include "logbook_send.h"
#include "logbook_start.h"
#include "storage_boot.h"

#define MEMORY 16384 /* about 180 lines */
#define MAX_LINE 384
#define MAX_SECRET 172 /* so much goes at the end of a longer line: a secret can start there, and nobody would know it */
#define MAX_PART 32
#define MAX_TEXT 200
#define MAX_MESSAGE 2048

typedef struct {
    int64_t uptime_us;
    double time; /* 0: the clock was not set */
    uint32_t boot, number;
    uint8_t level;
    char text[MAX_PART + 1 + MAX_TEXT + 1]; /* the part, a zero, and the text */
} line_t;

RTC_NOINIT_ATTR static uint32_t s_memory[MEMORY / sizeof(uint32_t)];
static atomic_flag s_busy = ATOMIC_FLAG_INIT; /* the next six. Who writes a line never waits for it */
static kept_text_t *s_kept;
static uint32_t s_next; /* number */
static unsigned s_lost;
static char *s_secret[LOGBOOK_SECRETS];
static char s_line[MAX_LINE];
static line_t s_entry;
static atomic_uint s_missed; /* lines that found it busy */
static atomic_int s_level = LOGBOOK_WARNING;
static atomic_uint s_level_end; /* s since the start. 0: none */
static vprintf_like_t s_console;

static void take(void)
{
    while (atomic_flag_test_and_set(&s_busy)) vTaskDelay(1);
}
static void give(void) { atomic_flag_clear(&s_busy); }

logbook_level_t logbook_level_read(void)
{
    const unsigned end = atomic_load(&s_level_end);
    return end && esp_timer_get_time() / 1000000 >= end ? LOGBOOK_WARNING : atomic_load(&s_level);
}

void logbook_level_set(logbook_level_t level, unsigned seconds)
{
    atomic_store(&s_level_end, 0);
    atomic_store(&s_level, level);
    if (seconds) atomic_store(&s_level_end, esp_timer_get_time() / 1000000 + seconds);
}

/* ESP-IDF writes a line as: E (1234) part: text. Returns the text and ends the part. NULL: another form */
static char *split(char *line, char **part)
{
    *part = strstr(line, ") ");
    char *text = *part ? strstr(*part, ": ") : NULL;
    if (!text) return NULL;
    *part += 2;
    *text = 0;
    return text + 2;
}

/* A line holds only these characters, so a secret in it must have the same ones. */
static void clean_characters(char *text)
{
    for (char *c = text; *c; c++) if (*c < ' ' || *c > '~') *c = '?';
}

static void add(int level, char *part, char *text)
{
    const unsigned missed = atomic_exchange(&s_missed, 0);
    text[strcspn(text, "\r\n")] = 0;
    clean_characters(text);
    log_filter_clean(text, (const char *const *)s_secret, LOGBOOK_SECRETS);
    s_next += missed;
    s_entry = (line_t){.uptime_us = esp_timer_get_time(), .boot = storage_boot_count(), .number = s_next++, .level = level};
    if (internet_clock_init() != ESP_OK || !internet_clock_read(&s_entry.time)) s_entry.time = 0;
    snprintf(s_entry.text, MAX_PART + 1, "%s", part);
    const size_t at = strlen(s_entry.text) + 1;
    snprintf(s_entry.text + at, MAX_TEXT + 1, "%s", text);
    const uint32_t first = s_kept->first;
    kept_text_add(s_kept, &s_entry, offsetof(line_t, text) + at + strlen(text));
    s_lost += missed + s_kept->first - first;
}

/* It runs in the task that writes the line. */
static int take_line(const char *format, va_list values)
{
    static const char letters[] = "?EWID";
    va_list copy;
    va_copy(copy, values);
    const int printed = s_console(format, copy);
    va_end(copy);
    const char *letter = *format ? strchr(letters, *format) : NULL;
    const int level = letter ? letter - letters : 0;
    if (!level || level > (int)logbook_level_read()) return printed;
    if (atomic_flag_test_and_set(&s_busy)) {
        atomic_fetch_add(&s_missed, 1);
        return printed;
    }
    if (vsnprintf(s_line, MAX_LINE, format, values) >= MAX_LINE) s_line[MAX_LINE - 1 - MAX_SECRET] = 0;
    char *part, *text = split(s_line, &part);
    if (text) add(level, part, text);
    give();
    return printed;
}

esp_err_t logbook_start_init(void)
{
    if (s_kept) return ESP_OK;
    const esp_err_t err = storage_boot_init();
    if (err != ESP_OK) return err;
    s_kept = kept_text_init(s_memory, sizeof s_memory);
    s_console = esp_log_set_vprintf(vprintf); /* only to read it */
    esp_log_set_vprintf(take_line);
    return ESP_OK;
}

static esp_err_t check(void) { return s_kept ? ESP_OK : ESP_ERR_INVALID_STATE; }
esp_err_t logbook_send_init(void) { return check(); }
esp_err_t logbook_level_init(void) { return check(); }
esp_err_t logbook_secret_init(void) { return check(); }
esp_err_t logbook_count_init(void) { return check(); }

void logbook_secret_set(logbook_secret_t which, const char *text)
{
    char *copy = strdup(text);
    if (copy) clean_characters(copy);
    take();
    char *old = s_secret[which];
    s_secret[which] = copy;
    give();
    free(old);
}

logbook_count_t logbook_count_read(void)
{
    take();
    const logbook_count_t count = {s_kept->next - s_kept->first, s_lost + atomic_load(&s_missed)};
    give();
    return count;
}

bool logbook_send_waiting(void)
{
    take();
    const bool waiting = s_kept->next != s_kept->first;
    give();
    return waiting;
}

/* number NULL: the oldest one */
static bool read_line(const uint32_t *number, line_t *out, uint32_t *found)
{
    memset(out, 0, sizeof *out);
    take(); /* only for one line, so that few other lines get lost */
    *found = number ? *number : s_kept->first;
    const size_t size = kept_text_read(s_kept, *found, out, sizeof *out - 1);
    give();
    return size > 0;
}

static void escape(char *out, const char *text)
{
    for (; *text; text++) {
        if (*text == '"' || *text == '\\') *out++ = '\\';
        *out++ = *text;
    }
    *out = 0;
}

static int write_line(char *out, size_t room, const line_t *line)
{
    static const char *const level[] = {"", "error", "warning", "info", "debug"};
    char part[2 * MAX_PART + 1], text[2 * MAX_TEXT + 1], time[24] = "null";
    escape(part, line->text);
    escape(text, line->text + strlen(line->text) + 1);
    if (line->time > 0) snprintf(time, sizeof time, "%.3f", line->time);
    return snprintf(out, room, "{\"uptime\":%.3f,\"time\":%s,\"level\":\"%s\",\"part\":\"%s\",\"text\":\"%s\"}", line->uptime_us * 1e-6, time,
                    level[line->level <= LOGBOOK_DEBUG ? line->level : 0], part, text);
}

char *logbook_send_read(uint32_t *last)
{
    line_t line;
    uint32_t at;
    if (!read_line(NULL, &line, &at)) return NULL;
    char *message = malloc(MAX_MESSAGE + 1);
    if (!message) return NULL;
    const uint32_t boot = line.boot, first = line.number, start = at;
    size_t size = snprintf(message, MAX_MESSAGE, "{\"boot\":%lu,\"index\":%lu,\"lines\":[", (unsigned long)boot, (unsigned long)first);
    do {
        const int length = write_line(message + size, MAX_MESSAGE - size, &line);
        if (size + length + 2 > MAX_MESSAGE) break; /* the first one always fits */
        size += length;
        message[size++] = ',';
        *last = at++;
    } while (read_line(&at, &line, &at) && line.boot == boot && line.number == first + (at - start));
    strcpy(message + size - 1, "]}");
    char *small = realloc(message, size + 2);
    return small ? small : message;
}

void logbook_send_remove(uint32_t last)
{
    take();
    kept_text_remove(s_kept, last);
    give();
}
