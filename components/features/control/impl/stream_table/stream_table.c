#include "stream_table.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "metric_table_stream.h"

#define MESSAGES 5 /* per second and stream, or one for each sample of a slower stream */
#define MAX_STREAMS 16
#define MAX_TEXT 4096
#define MAX_NAMES 2200 /* with so many names, the values still fit */

typedef struct {
    metric_table_metric_t metric;
    int topic; /* negative: none */
    bool down;
} source_t;

struct stream {
    stream_t *next;
    int side, rate;
    char *session, *names;
    uint32_t end; /* tick */
    bool due, ended;
    uint32_t index; /* of the next sample */
    double time;    /* of the first sample in value */
    unsigned count, room; /* samples in value */
    unsigned width;       /* values in a sample */
    source_t *source;
    double *value;
};

static void delete(stream_t *s)
{
    free(s->session);
    free(s->names);
    free(s->source);
    free(s->value);
    free(s);
}

unsigned stream_table_used(const stream_table_t *table)
{
    unsigned used = 0;
    for (const stream_t *s = table->first; s; s = s->next) used += s->width * s->rate;
    return used;
}

static stream_t **find(stream_table_t *table, int side, const char *session)
{
    stream_t **s = &table->first;
    while (*s && ((*s)->side != side || strcmp((*s)->session, session) != 0)) s = &(*s)->next;
    return s;
}

static bool find_source(const char *name, stream_table_count_t count, source_t *out)
{
    *out = (source_t){.metric = metric_table_stream_find(name), .topic = -1};
    if (out->metric != METRIC_TABLE_METRICS) return true;
    const char *wanted = metric_table_stream_find_topic(name, &out->down), *topic;
    uint32_t up, down;
    out->metric = METRIC_TABLE_SENT; /* the same kind of number */
    for (int i = 0; wanted && count && count(i, &topic, &up, &down); i++) {
        if (strcmp(topic, wanted) == 0) out->topic = i;
    }
    return out->topic >= 0;
}

static const char *read_sources(stream_t *s, const cJSON *list, stream_table_count_t count)
{
    if (!cJSON_IsArray(list) || !list->child) return "metrics must be a list of names";
    if (strlen(s->names) > MAX_NAMES) return "The list of metrics is too long";
    s->width = cJSON_GetArraySize(list);
    s->source = calloc(s->width, sizeof *s->source);
    source_t *out = s->source;
    const cJSON *name;
    cJSON_ArrayForEach(name, list) {
        if (!out || !cJSON_IsString(name) || !find_source(name->valuestring, count, out)) return "A metric is not known";
        if (!metric_table_stream_offers(out->metric, s->rate)) return "A metric does not have this rate";
        out++;
    }
    return NULL;
}

/* Returns the error code, or NULL. */
static const char *check(const stream_table_t *table, stream_t *s, const cJSON *list, stream_table_count_t count, const char **text)
{
    *text = "Not enough memory";
    if (!s->session || !s->names) return "failed";
    *text = read_sources(s, list, count);
    if (*text) return "bad_request";
    unsigned streams = 0;
    for (const stream_t *other = table->first; other; other = other->next) streams++;
    *text = streams >= MAX_STREAMS ? "At most 16 streams run at a time" : "Too many values per second";
    if (streams >= MAX_STREAMS || stream_table_used(table) + s->width * s->rate > STREAM_TABLE_BUDGET) return "over_budget";
    s->room = s->rate > MESSAGES ? s->rate / MESSAGES : 1;
    s->value = calloc(s->room * s->width, sizeof *s->value);
    *text = s->value ? NULL : "Not enough memory";
    return s->value ? NULL : "failed";
}

const char *stream_table_start(stream_table_t *table, int side, const stream_table_request_t *request, stream_table_count_t count, const char **text)
{
    const uint32_t end = table->tick + (uint32_t)(request->hold * STREAM_TABLE_TICKS);
    stream_t *old = *find(table, side, request->session);
    if (old) {
        const bool same = old->rate == request->rate && strcmp(old->names, request->metrics) == 0;
        if (same) {
            old->end = end;
            old->ended = false;
        }
        *text = same ? NULL : "This session runs with other metrics or another rate";
        return same ? NULL : "bad_request";
    }
    stream_t *s = calloc(1, sizeof *s);
    *text = "Not enough memory";
    if (!s) return "failed";
    *s = (stream_t){.side = side, .rate = request->rate, .end = end, .session = strdup(request->session), .names = strdup(request->metrics)};
    cJSON *list = cJSON_Parse(request->metrics);
    const char *error = check(table, s, list, count, text);
    cJSON_Delete(list);
    if (error) {
        delete(s);
        return error;
    }
    s->next = table->first;
    table->first = s;
    return NULL;
}

void stream_table_stop(stream_table_t *table, int side, const char *session)
{
    for (stream_t **at = &table->first; *at;) {
        stream_t *s = *at;
        if (s->side != side || (session && strcmp(s->session, session) != 0)) {
            at = &s->next;
            continue;
        }
        *at = s->next;
        delete(s);
    }
}

uint32_t stream_table_next(stream_table_t *table)
{
    uint32_t needed = 0;
    table->tick++;
    for (stream_t *s = table->first; s; s = s->next) {
        s->ended = (int32_t)(table->tick - s->end) > 0;
        s->due = !s->ended && table->tick % (STREAM_TABLE_TICKS / s->rate) == 0;
        for (unsigned i = 0; s->due && i < s->width; i++) if (s->source[i].topic < 0) needed |= 1U << s->source[i].metric;
    }
    return needed;
}

void stream_table_add(stream_table_t *table, const double value[METRIC_TABLE_METRICS], stream_table_count_t count, double time)
{
    for (stream_t *s = table->first; s; s = s->next) {
        if (!s->due || s->count == s->room) continue;
        double *out = &s->value[s->count * s->width];
        if (!s->count++) s->time = time;
        s->due = false;
        s->index++;
        for (unsigned i = 0; i < s->width; i++) {
            const source_t from = s->source[i];
            const char *topic;
            uint32_t up, down;
            out[i] = value[from.metric];
            if (from.topic >= 0) out[i] = count && count(from.topic, &topic, &up, &down) ? (from.down ? down : up) : 0;
        }
    }
}

static char *write_message(stream_t *s)
{
    char *text = malloc(MAX_TEXT + 1), time[24] = "null", number[32];
    const unsigned count = s->count;
    s->count = 0;
    if (!text) return NULL;
    if (s->time > 0) snprintf(time, sizeof time, "%.3f", s->time);
    size_t size = snprintf(text, MAX_TEXT, "{\"session\":\"%s\",\"index\":%lu,\"time\":%s,\"rate\":%d,\"metrics\":%s,\"samples\":[", s->session,
                           (unsigned long)(s->index - count), time, s->rate, s->names);
    for (unsigned i = 0; i < count * s->width && size < MAX_TEXT; i++) {
        const bool first = i % s->width == 0, last = (i + 1) % s->width == 0;
        metric_table_stream_write_value(s->source[i % s->width].metric, s->value[i], number, sizeof number);
        size += snprintf(text + size, MAX_TEXT - size, "%s%s%s%s", first ? "[" : "", number, last ? "]" : "", i + 1 < count * s->width ? "," : "]}");
    }
    char *small = realloc(text, size + 1);
    return small ? small : text;
}

char *stream_table_take(stream_table_t *table, int *side)
{
    for (stream_t **at = &table->first; *at;) {
        stream_t *s = *at;
        *side = s->side;
        if (s->count == s->room || (s->ended && s->count)) return write_message(s);
        if (!s->ended) {
            at = &s->next;
            continue;
        }
        *at = s->next;
        delete(s);
    }
    return NULL;
}
