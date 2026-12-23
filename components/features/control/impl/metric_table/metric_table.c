#include "metric_table.h"
#include "metric_table_stream.h"
#include <math.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The server reads the catalogue again only with a new number. A test fails when the text changes without it. */
#define REVISION 4
#define MAX_TEXT 4096
#define NO_LEVEL 0 /* no warning level of this table is 0 */

typedef struct {
    const char *name, *key, *label, *description, *unit;
    float min, max; /* equal: no range */
    float low, high;
    unsigned char period, decimals;
    enum { NUMBER, BOOL, FIX, COUNTER } type;
    bool hidden; /* not for a chart */
    enum { ON_ITS_PERIOD, MEDIUM, FAST, COUNTS } speed; /* of a stream */
} metric_t;

#define RATES 4
static const unsigned char s_rates[][RATES] = {[MEDIUM] = {10}, [FAST] = {10, 20, 50, 100}, [COUNTS] = {1, 2, 5, 10}};

/* The names, units, periods and keys: wiki Mower-Protocol, sections 16.4 and 16.5. In the order of the parts. */
static const metric_t s_metric[METRIC_TABLE_METRICS] = {
    [METRIC_TABLE_LATITUDE] = {"position.lat", "position.lat", "Latitude", "Latitude of the middle of the drive axle.", "degrees", .period = 1, .decimals = 8, .hidden = true, .speed = MEDIUM},
    [METRIC_TABLE_LONGITUDE] = {"position.lon", "position.lon", "Longitude", "Longitude of the middle of the drive axle.", "degrees", .period = 1, .decimals = 8, .hidden = true, .speed = MEDIUM},
    [METRIC_TABLE_HEADING] = {"position.heading", "position.heading", "Heading", "Direction of the front, clockwise from north. Unknown until the mower drives a little after a start.", "degrees", .max = 360, .period = 1, .decimals = 1, .hidden = true, .speed = MEDIUM},
    [METRIC_TABLE_HEIGHT] = {"position.alt", NULL, "Altitude", "Height of the antenna above the sea.", "m", .period = 1, .decimals = 3, .speed = MEDIUM},
    [METRIC_TABLE_GROUND_SPEED] = {"position.speed", NULL, "Ground speed", "Speed of the GNSS antenna over the ground.", "m/s", .max = 2, .period = 1, .decimals = 2, .speed = MEDIUM},
    [METRIC_TABLE_FIX] = {"gnss.fix", "gnss.fix", "RTK fix", "Quality of the position.", "", .period = 1, .type = FIX, .speed = MEDIUM},
    [METRIC_TABLE_SATELLITES] = {"gnss.sats", NULL, "Satellites", "Satellites used for the position.", "", .max = 40, .period = 1},
    [METRIC_TABLE_ACCURACY] = {"gnss.accuracy", NULL, "Position accuracy", "Estimated horizontal accuracy.", "m", .period = 1, .decimals = 3, .speed = MEDIUM},
    [METRIC_TABLE_CORRECTION_AGE] = {"gnss.correction_age", NULL, "Correction age", "Age of the last correction.", "s", .period = 1, .decimals = 1},
    /* A 12 V lead-acid battery. The lowest voltage of all tests with full load was 11.34 V. */
    [METRIC_TABLE_VOLTS] = {"battery.v", NULL, "Battery voltage", "Voltage at the fuse box. It is about 0.2 V lower than at the battery while the wheels run.", "V", .min = 10, .max = 15, .low = 11.3f, .period = 1, .decimals = 2, .speed = FAST},
    [METRIC_TABLE_LEVEL] = {"battery.pct", "battery.level", "Battery level", "Charge left, estimated from the voltage at rest.", "%", .max = 100, .low = 20, .period = 10},
    [METRIC_TABLE_LEFT_SPEED] = {"drive.left.speed", NULL, "Left wheel speed", "Speed of the left wheel, negative backward.", "m/s", .min = -2, .max = 2, .period = 1, .decimals = 3, .speed = FAST},
    [METRIC_TABLE_RIGHT_SPEED] = {"drive.right.speed", NULL, "Right wheel speed", "Speed of the right wheel, negative backward.", "m/s", .min = -2, .max = 2, .period = 1, .decimals = 3, .speed = FAST},
    [METRIC_TABLE_LEFT_RPM] = {"drive.left.rpm", NULL, "Left wheel rpm", "Turns of the left wheel per minute.", "rpm", .min = -130, .max = 130, .period = 1, .decimals = 1, .speed = FAST},
    [METRIC_TABLE_RIGHT_RPM] = {"drive.right.rpm", NULL, "Right wheel rpm", "Turns of the right wheel per minute.", "rpm", .min = -130, .max = 130, .period = 1, .decimals = 1, .speed = FAST},
    [METRIC_TABLE_BLADE_ON] = {"blade.on", "blade.on", "Blade on", "Whether the blade is switched on.", "", .period = 1, .type = BOOL, .hidden = true},
    [METRIC_TABLE_BLADE_RPM] = {"blade.rpm", NULL, "Blade rpm", "Turns of the blade per minute.", "rpm", .max = 3300, .period = 1, .speed = FAST},
    [METRIC_TABLE_LOAD] = {"system.cpu", NULL, "Processor load", "Load of both cores together.", "%", .max = 100, .high = 90, .period = 10},
    [METRIC_TABLE_LOAD_0] = {"system.core0", NULL, "Load of core 0", "Load of the first core.", "%", .max = 100, .period = 10},
    [METRIC_TABLE_LOAD_1] = {"system.core1", NULL, "Load of core 1", "Load of the second core.", "%", .max = 100, .period = 10},
    [METRIC_TABLE_MEMORY_FREE] = {"system.memory.free", NULL, "Free memory", "Free internal memory.", "B", .period = 10},
    [METRIC_TABLE_MEMORY_MIN_FREE] = {"system.memory.min_free", NULL, "Least free memory", "Least free internal memory since the start.", "B", .period = 10},
    [METRIC_TABLE_MEMORY_LARGEST] = {"system.memory.largest", NULL, "Largest free block", "Largest free block of the internal memory.", "B", .period = 10},
    [METRIC_TABLE_MEMORY_USED] = {"system.memory.pct", NULL, "Memory used", "Part of the internal memory in use.", "%", .max = 100, .period = 10},
    [METRIC_TABLE_SETTINGS_USED] = {"system.nvs.pct", NULL, "Settings area used", "Part of the settings flash in use.", "%", .max = 100, .period = 10},
    [METRIC_TABLE_TEMPERATURE] = {"system.temperature", NULL, "Chip temperature", "Temperature of the processor.", "°C", .high = 85, .period = 10, .decimals = 1},
    [METRIC_TABLE_SIGNAL] = {"signal.rssi", "signal.strength", "Mobile signal", "Signal of the mobile network, read once a minute.", "dBm", .min = -113, .max = -51, .low = -95, .period = 60},
    [METRIC_TABLE_PHONE_SIGNAL] = {"direct.rssi", NULL, "Signal of the phone", "Signal of the device on the Wi-Fi of the mower. Unknown without a device.", "dBm", .min = -100, .max = -20, .low = -80, .period = 10},
    [METRIC_TABLE_SENT] = {"usage.total.up", NULL, "Data sent", "Bytes sent over the mobile connection since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
    [METRIC_TABLE_RECEIVED] = {"usage.total.down", NULL, "Data received", "Bytes received over the mobile connection since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
    [METRIC_TABLE_CORRECTIONS_SENT] = {"usage.ntrip.up", NULL, "Correction data sent", "Bytes sent to the NTRIP server since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
    [METRIC_TABLE_CORRECTIONS_RECEIVED] = {"usage.ntrip.down", NULL, "Correction data received", "Bytes received from the NTRIP server since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
};

static const metric_t s_topics[] = {
    {"usage.mqtt.up.*", NULL, "Data sent, by topic", "Bytes sent on one MQTT topic since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
    {"usage.mqtt.down.*", NULL, "Data received, by topic", "Bytes received on one MQTT topic since the start.", "B", .period = 60, .type = COUNTER, .speed = COUNTS},
};

/* Each part holds the metrics whose names start with its name. */
static const struct { const char *name, *label; } s_part[] = {
    {"index", NULL}, {"position", "Position"}, {"gnss", "GNSS"}, {"battery", "Battery"}, {"drive", "Drive"},
    {"blade", "Blade"}, {"system", "System"}, {"signal", "Signal"}, {"direct", "Direct link"}, {"usage", "Data usage"},
};
#define PARTS (sizeof s_part / sizeof *s_part)

_Static_assert(METRIC_TABLE_METRICS <= 32, "due has a bit for each metric");

typedef struct {
    char *text; /* NULL: no memory, or it did not fit */
    size_t size;
} writer_t;

static void add(writer_t *out, const char *format, ...)
{
    if (!out->text) return;
    va_list values;
    va_start(values, format);
    const int length = vsnprintf(out->text + out->size, MAX_TEXT + 1 - out->size, format, values);
    va_end(values);
    if (length >= 0 && out->size + length <= MAX_TEXT) {
        out->size += length;
        return;
    }
    free(out->text);
    out->text = NULL;
}

/* A comma after the last entry becomes the end. */
static char *finish(writer_t *out, const char *end)
{
    if (out->text && out->text[out->size - 1] == ',') out->size--;
    add(out, "%s", end);
    char *small = out->text ? realloc(out->text, out->size + 1) : NULL;
    return small ? small : out->text;
}

static void add_metric(writer_t *out, const metric_t *m)
{
    static const char *const type[] = {[NUMBER] = "number", [BOOL] = "bool", [FIX] = "enum", [COUNTER] = "number"};
    add(out, "{\"name\":\"%s\",", m->name);
    if (m->key) add(out, "\"key\":\"%s\",", m->key);
    add(out, "\"label\":\"%s\",\"description\":\"%s\",\"unit\":\"%s\",", m->label, m->description, m->unit);
    add(out, "\"kind\":\"%s\",\"type\":\"%s\",\"period\":%u,\"rates\":[", m->type == COUNTER ? "counter" : "gauge", type[m->type], m->period);
    for (int i = 0; i < RATES && s_rates[m->speed][i]; i++) add(out, "%s%u", i ? "," : "", s_rates[m->speed][i]);
    add(out, "],\"chart\":%s", m->hidden ? "false" : "true");
    if (m->min != m->max) add(out, ",\"min\":%g,\"max\":%g", m->min, m->max);
    if (m->low != NO_LEVEL) add(out, ",\"low\":%g", m->low);
    if (m->high != NO_LEVEL) add(out, ",\"high\":%g", m->high);
    if (m->type == NUMBER || m->type == COUNTER) add(out, ",\"decimals\":%u", m->decimals);
    if (m->type == FIX) add(out, ",\"values\":[\"none\",\"single\",\"dgps\",\"rtk_float\",\"rtk_fixed\"]");
    add(out, "},");
}

static void add_metrics(writer_t *out, const char *part, const metric_t *from, unsigned count)
{
    const size_t length = strlen(part);
    for (unsigned i = 0; i < count; i++) if (strncmp(from[i].name, part, length) == 0 && from[i].name[length] == '.') add_metric(out, &from[i]);
}

unsigned metric_table_period(metric_table_metric_t metric) { return s_metric[metric].period; }

metric_table_metric_t metric_table_stream_find(const char *name)
{
    unsigned i = 0;
    while (i < METRIC_TABLE_METRICS && strcmp(name, s_metric[i].name) != 0) i++;
    return i;
}

const char *metric_table_stream_find_topic(const char *name, bool *down)
{
    for (unsigned i = 0; i < sizeof s_topics / sizeof *s_topics; i++) {
        const size_t length = strlen(s_topics[i].name) - 1;
        *down = i;
        if (strncmp(name, s_topics[i].name, length) == 0) return name + length;
    }
    return NULL;
}

bool metric_table_stream_offers(metric_table_metric_t metric, int rate)
{
    for (int i = 0; i < RATES; i++) if (rate > 0 && s_rates[s_metric[metric].speed][i] == rate) return true;
    return false;
}

const char *metric_table_part(unsigned n) { return n < PARTS ? s_part[n].name : NULL; }

char *metric_table_write_part(unsigned n)
{
    writer_t out = {malloc(MAX_TEXT + 1), 0};
    add(&out, "{\"revision\":%u,", REVISION);
    if (n == 0) {
        add(&out, "\"parts\":[");
        for (unsigned i = 1; i < PARTS; i++) add(&out, "\"%s\",", s_part[i].name);
        return finish(&out, "]}");
    }
    add(&out, "\"label\":\"%s\",\"metrics\":[", s_part[n].label);
    add_metrics(&out, s_part[n].name, s_metric, METRIC_TABLE_METRICS);
    add_metrics(&out, s_part[n].name, s_topics, sizeof s_topics / sizeof *s_topics);
    return finish(&out, "]}");
}

void metric_table_stream_write_value(metric_table_metric_t metric, double value, char *out, size_t size)
{
    const metric_t *m = &s_metric[metric];
    if (!isfinite(value)) snprintf(out, size, "null");
    else if (m->type == BOOL) snprintf(out, size, value ? "true" : "false");
    else snprintf(out, size, "%.*f", m->decimals, value);
}

char *metric_table_write_telemetry(uint32_t boot, double time, uint32_t due, const double value[METRIC_TABLE_METRICS], const metric_table_topic_t *topics, unsigned count)
{
    char number[32];
    writer_t out = {malloc(MAX_TEXT + 1), 0};
    if (time > 0) add(&out, "{\"time\":%.3f,", time);
    else add(&out, "{\"time\":null,");
    add(&out, "\"boot\":%lu,\"metrics\":{", (unsigned long)boot);
    for (unsigned i = 0; i < METRIC_TABLE_METRICS; i++) {
        if (!(due & 1U << i)) continue;
        metric_table_stream_write_value(i, value[i], number, sizeof number);
        add(&out, "\"%s\":%s,", s_metric[i].name, number);
    }
    for (unsigned i = 0; i < count; i++) add(&out, "\"usage.mqtt.%s.%s\":%lu,", topics[i].direction, topics[i].topic, (unsigned long)topics[i].bytes);
    return finish(&out, "}}");
}
