#include "control_message.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "geometry.h"

#define ID_CHARACTERS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
#define FILE_CHARACTERS ID_CHARACTERS "."
#define MAX_PARTS 8
#define MAX_PART 2048
#define MAX_RPM 3000
#define HOLD_S 10
#define MAX_HOLD_S 60
#define MAX_RATE 1000
#define LEVEL_S 600
#define MAX_LEVEL_S 3600
#define IDLE CONTROL_MESSAGE_IN_IDLE
#define MANUAL CONTROL_MESSAGE_IN_MANUAL
#define FAULT CONTROL_MESSAGE_IN_FAULT
#define ANY (IDLE | MANUAL | FAULT)

static const char *const s_limit[CONTROL_MESSAGE_LIMITS] = {"max", "transit", "edge", "fill", "manual"};

static bool read_limits(const cJSON *root, control_message_command_t *out)
{
    const cJSON *limits = cJSON_GetObjectItemCaseSensitive(root, "limits");
    if (!cJSON_IsObject(limits) || !limits->child) return false;
    const cJSON *field;
    cJSON_ArrayForEach(field, limits) {
        int i = 0;
        while (i < CONTROL_MESSAGE_LIMITS && strcmp(field->string, s_limit[i]) != 0) i++;
        if (i == CONTROL_MESSAGE_LIMITS) return false;
        if (!cJSON_IsNull(field) && !(cJSON_IsNumber(field) && field->valuedouble >= 0)) return false;
        out->change[i] = cJSON_IsNull(field) ? CONTROL_MESSAGE_DEFAULT : CONTROL_MESSAGE_SET;
        out->limit[i] = cJSON_IsNull(field) ? 0 : field->valuedouble;
    }
    return true;
}

/* 0 if it is not a whole number from 1 to max */
static int read_count(const cJSON *number, int max)
{
    const double v = cJSON_IsNumber(number) ? number->valuedouble : 0;
    return v >= 1 && v <= max && v == floor(v) ? (int)v : 0;
}

static bool read_part(const cJSON *root, control_message_command_t *out)
{
    const char *data = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "data"));
    out->parts = read_count(cJSON_GetObjectItemCaseSensitive(root, "parts"), MAX_PARTS);
    out->part = read_count(cJSON_GetObjectItemCaseSensitive(root, "part"), out->parts);
    const size_t length = data ? strlen(data) : 0;
    if (!out->part || !length || length > MAX_PART) return false;
    for (size_t i = 0; i < length; i++) if ((unsigned char)data[i] > 127) return false;
    out->data = malloc(length + 1);
    if (out->data) memcpy(out->data, data, length + 1);
    return out->data;
}

static bool read_name(const char *name, char *out, size_t size)
{
    const size_t length = name ? strlen(name) : 0;
    if (!length || length >= size || strspn(name, FILE_CHARACTERS) != length) return false;
    memcpy(out, name, length + 1);
    return true;
}

static bool read_update(const cJSON *root, control_message_command_t *out)
{
    const cJSON *file = cJSON_GetObjectItemCaseSensitive(root, "file"), *size = cJSON_GetObjectItemCaseSensitive(root, "size");
    if (!read_name(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "version")), out->version, sizeof out->version)) return false;
    if (file && !read_name(cJSON_GetStringValue(file), out->file, sizeof out->file)) return false;
    if (!file) snprintf(out->file, sizeof out->file, "%s.bin", out->version);
    out->size = read_count(size, INT_MAX);
    return !size || out->size;
}

static bool read_blade(const cJSON *root, control_message_command_t *out)
{
    const cJSON *on = cJSON_GetObjectItemCaseSensitive(root, "on"), *rpm = cJSON_GetObjectItemCaseSensitive(root, "rpm");
    out->on = cJSON_IsTrue(on);
    if (!out->on) return cJSON_IsFalse(on);
    if (!cJSON_IsNumber(rpm) || !(rpm->valuedouble >= 0 && rpm->valuedouble <= MAX_RPM)) return false;
    out->rpm = rpm->valuedouble;
    return true;
}

/* The request to the caster is lines of text with user:password in it. first, last: the characters that it can carry here */
static bool read_text(const cJSON *root, const char *key, char out[CONTROL_MESSAGE_CASTER_TEXT], unsigned char first, unsigned char last, char never)
{
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, key));
    if (!text || strlen(text) >= CONTROL_MESSAGE_CASTER_TEXT) return false;
    for (const char *c = text; *c; c++) {
        if ((unsigned char)*c < first || (unsigned char)*c > last || *c == 127 || *c == never) return false;
    }
    strcpy(out, text);
    return true;
}

static bool read_caster(const cJSON *root, control_message_command_t *out)
{
    out->caster = calloc(1, sizeof *out->caster);
    if (!out->caster) return false;
    control_message_caster_t *c = out->caster;
    c->port = read_count(cJSON_GetObjectItemCaseSensitive(root, "port"), 65535);
    return c->port && read_text(root, "host", c->host, '!', '~', 0) && c->host[0] && read_text(root, "mountpoint", c->mountpoint, '!', '~', 0) &&
           c->mountpoint[0] && read_text(root, "user", c->user, ' ', 255, ':') && read_text(root, "password", c->password, ' ', 255, 0);
}

static bool read_id(const cJSON *root, const char *key, char out[65])
{
    const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, key));
    const size_t length = id ? strlen(id) : 0;
    if (!length || length > 64 || strspn(id, ID_CHARACTERS) != length) return false;
    memcpy(out, id, length + 1);
    return true;
}

static bool read_stream(const cJSON *root, control_message_command_t *out)
{
    const cJSON *metrics = cJSON_GetObjectItemCaseSensitive(root, "metrics"), *hold = cJSON_GetObjectItemCaseSensitive(root, "hold");
    out->rate = read_count(cJSON_GetObjectItemCaseSensitive(root, "rate"), MAX_RATE);
    out->hold = hold ? cJSON_IsNumber(hold) ? hold->valuedouble : 0 : HOLD_S;
    if (!read_id(root, "session", out->session) || !out->rate || !(out->hold > 0 && out->hold <= MAX_HOLD_S) || !cJSON_IsArray(metrics)) return false;
    out->data = cJSON_PrintUnformatted(metrics);
    return out->data;
}

const char *control_message_level(int level)
{
    static const char *const name[] = {"error", "warning", "info", "debug"};
    return level >= 1 && level <= 4 ? name[level - 1] : NULL;
}

static bool read_level(const cJSON *root, control_message_command_t *out)
{
    const char *level = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "level"));
    const cJSON *seconds = cJSON_GetObjectItemCaseSensitive(root, "seconds");
    out->seconds = seconds ? read_count(seconds, MAX_LEVEL_S) : LEVEL_S;
    out->level = 1;
    while (level && control_message_level(out->level) && strcmp(control_message_level(out->level), level) != 0) out->level++;
    if (!level || !control_message_level(out->level) || !out->seconds) return false;
    if (out->level <= 2) out->seconds = 0;
    return true;
}

static bool read_session(const cJSON *root, control_message_command_t *out)
{
    return !cJSON_GetObjectItemCaseSensitive(root, "session") || read_id(root, "session", out->session);
}

static const struct {
    const char *name;
    control_message_kind_t kind;
    control_message_rule_t rule;
    bool (*read)(const cJSON *root, control_message_command_t *out); /* the parameters. NULL: none */
} s_commands[] = {
    {"stop", CONTROL_MESSAGE_STOP, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"manual_start", CONTROL_MESSAGE_MANUAL_START, {CONTROL_MESSAGE_EACH_SIDE, IDLE, false}, NULL},
    {"manual_stop", CONTROL_MESSAGE_MANUAL_STOP, {CONTROL_MESSAGE_EACH_SIDE, MANUAL, false}, NULL},
    {"blade", CONTROL_MESSAGE_BLADE, {CONTROL_MESSAGE_EACH_SIDE, MANUAL, false}, read_blade},
    {"clear_fault", CONTROL_MESSAGE_CLEAR_FAULT, {CONTROL_MESSAGE_EACH_SIDE, FAULT, true}, NULL},
    {"speed_limit", CONTROL_MESSAGE_SPEED_LIMIT, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, read_limits},
    {"cert", CONTROL_MESSAGE_CERT, {CONTROL_MESSAGE_ONLY_LINK, IDLE | FAULT, true}, read_part},
    {"status", CONTROL_MESSAGE_STATUS, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"tasks", CONTROL_MESSAGE_TASKS, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"memory", CONTROL_MESSAGE_MEMORY, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"network", CONTROL_MESSAGE_NETWORK, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"geometry", CONTROL_MESSAGE_GEOMETRY, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"ntrip_set", CONTROL_MESSAGE_NTRIP_SET, {CONTROL_MESSAGE_ONLY_SERVER, ANY, true}, read_caster},
    {"ntrip_clear", CONTROL_MESSAGE_NTRIP_CLEAR, {CONTROL_MESSAGE_ONLY_SERVER, ANY, true}, NULL},
    {"restart", CONTROL_MESSAGE_RESTART, {CONTROL_MESSAGE_EACH_SIDE, IDLE | FAULT, false}, NULL},
    {"ota", CONTROL_MESSAGE_OTA, {CONTROL_MESSAGE_ONLY_SERVER, IDLE, false}, read_update},
    {"monitor_start", CONTROL_MESSAGE_MONITOR_START, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, read_stream},
    {"monitor_stop", CONTROL_MESSAGE_MONITOR_STOP, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, read_session},
    {"log_level", CONTROL_MESSAGE_LOG_LEVEL, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, read_level},
};

static control_message_kind_t read_kind(const cJSON *root, control_message_command_t *out)
{
    if (!read_id(root, "id", out->id)) return CONTROL_MESSAGE_BAD;
    const char *cmd = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "cmd"));
    if (!cmd) return CONTROL_MESSAGE_BAD;
    strncpy(out->cmd, cmd, sizeof out->cmd - 1);
    size_t i = 0;
    while (i < sizeof s_commands / sizeof *s_commands && strcmp(cmd, s_commands[i].name) != 0) i++;
    if (i == sizeof s_commands / sizeof *s_commands) return CONTROL_MESSAGE_UNKNOWN;
    out->rule = s_commands[i].rule;
    const cJSON *expires = cJSON_GetObjectItemCaseSensitive(root, "expires_at");
    if (expires && !(cJSON_IsNumber(expires) && expires->valuedouble > 0)) return CONTROL_MESSAGE_BAD;
    out->expires_at = expires ? expires->valuedouble : 0;
    if (s_commands[i].read && !s_commands[i].read(root, out)) return CONTROL_MESSAGE_BAD;
    return s_commands[i].kind;
}

void control_message_read_command(const char *json, control_message_command_t *out)
{
    memset(out, 0, sizeof *out);
    cJSON *root = cJSON_Parse(json);
    out->kind = read_kind(root, out);
    cJSON_Delete(root);
}

static void wipe(void *secret, size_t size)
{
    for (size_t i = 0; i < size; i++) ((volatile char *)secret)[i] = 0;
}

void control_message_free_command(control_message_command_t *command)
{
    if (command->data) wipe(command->data, strlen(command->data));
    if (command->caster) wipe(command->caster, sizeof *command->caster);
    free(command->data);
    free(command->caster);
    command->data = NULL;
    command->caster = NULL;
}

bool control_message_read_setpoint(const char *json, control_message_setpoint_t *out)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq"), *v = cJSON_GetObjectItemCaseSensitive(root, "v"),
                *w = cJSON_GetObjectItemCaseSensitive(root, "w"), *time = cJSON_GetObjectItemCaseSensitive(root, "time");
    const bool valid = cJSON_IsNumber(seq) && cJSON_IsNumber(v) && cJSON_IsNumber(w);
    if (valid) *out = (control_message_setpoint_t){seq->valuedouble, cJSON_IsNumber(time) ? time->valuedouble : 0, v->valuedouble, w->valuedouble};
    cJSON_Delete(root);
    return valid && isfinite(out->seq) && isfinite(out->forward) && isfinite(out->turn);
}

static void add_text(cJSON *to, const char *key, const char *text)
{
    if (text) cJSON_AddStringToObject(to, key, text);
    else cJSON_AddNullToObject(to, key);
}

/* Four significant digits: a float as a double would fill the message with digits that mean nothing. */
static void add_number(cJSON *to, const char *key, float v)
{
    char text[24];
    snprintf(text, sizeof text, "%.4g", v);
    if (isfinite(v)) cJSON_AddRawToObject(to, key, text);
    else cJSON_AddNullToObject(to, key);
}

static void add_decimals(cJSON *to, const char *key, double v, int decimals)
{
    char text[32];
    snprintf(text, sizeof text, "%.*f", decimals, v);
    if (isfinite(v)) cJSON_AddRawToObject(to, key, text);
    else cJSON_AddNullToObject(to, key);
}

static void add_limits(cJSON *to, const char *key, const float *limits)
{
    cJSON *object = cJSON_AddObjectToObject(to, key);
    for (int i = 0; i < CONTROL_MESSAGE_LIMITS; i++) add_number(object, s_limit[i], limits[i]);
}

static void add_signal(cJSON *to, const char *key, int dbm)
{
    if (dbm) cJSON_AddNumberToObject(to, key, dbm);
    else cJSON_AddNullToObject(to, key);
}

static char *print(cJSON *root)
{
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}

static void add_part(cJSON *to, const char *key, control_message_part_t part)
{
    if (part == CONTROL_MESSAGE_NOT_ASKED) cJSON_AddNullToObject(to, key);
    else cJSON_AddBoolToObject(to, key, part == CONTROL_MESSAGE_ANSWERS);
}

char *control_message_write_status(const control_message_status_t *status)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "uptime", status->uptime);
    cJSON_AddStringToObject(root, "reset", status->reset);
    cJSON_AddBoolToObject(root, "clock", status->clock);
    add_decimals(root, "temperature", status->temperature, 1);
    char load[48];
    if (isfinite(status->load[0]) && isfinite(status->load[1])) snprintf(load, sizeof load, "[%.1f,%.1f]", status->load[0], status->load[1]);
    else strcpy(load, "[null,null]");
    cJSON_AddRawToObject(root, "load", load);
    add_text(root, "gateway", status->gateway);
    cJSON_AddStringToObject(root, "log_level", status->log_level);
    cJSON_AddBoolToObject(root, "crash_report", status->crash_report);
    cJSON *parts = cJSON_AddObjectToObject(root, "parts");
    add_part(parts, "motors", status->motors);
    add_part(parts, "gnss", status->gnss);
    add_part(parts, "gateway", status->gateway_board);
    add_part(parts, "modem", status->modem);
    add_part(parts, "wifi", status->wifi);
    return print(root);
}

/* Each task is one text: a tree of 32 tasks would take 20 KB for a moment. */
char *control_message_write_tasks(unsigned count, const control_message_task_t *tasks, unsigned listed)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "count", count);
    cJSON *list = cJSON_AddArrayToObject(root, "tasks");
    for (unsigned i = 0; i < listed; i++) {
        const control_message_task_t *t = &tasks[i];
        char text[128];
        snprintf(text, sizeof text, "{\"name\":\"%s\",\"core\":%s,\"priority\":%u,\"cpu\":%.1f,\"stack_free\":%u}", t->name,
                 t->core < 0 ? "null" : t->core ? "1" : "0", t->priority, t->cpu, (unsigned)t->stack_free);
        cJSON_AddItemToArray(list, cJSON_CreateRaw(text));
    }
    return print(root);
}

static void add_heap(cJSON *to, const char *key, const control_message_heap_t *heap)
{
    cJSON *object = cJSON_AddObjectToObject(to, key);
    cJSON_AddNumberToObject(object, "total", heap->total);
    cJSON_AddNumberToObject(object, "free", heap->free);
    cJSON_AddNumberToObject(object, "min_free", heap->min_free);
    cJSON_AddNumberToObject(object, "largest", heap->largest);
}

char *control_message_write_memory(const control_message_heap_t *internal, const control_message_heap_t *external, float settings, float identity)
{
    cJSON *root = cJSON_CreateObject();
    add_heap(root, "internal", internal);
    add_heap(root, "psram", external);
    cJSON *areas = cJSON_AddObjectToObject(root, "nvs");
    add_decimals(areas, "nvs", settings, 1);
    add_decimals(areas, "identity", identity, 1);
    return print(root);
}

static cJSON *add_connection(cJSON *to, const char *key, const control_message_connection_t *c)
{
    cJSON *object = cJSON_AddObjectToObject(to, key);
    cJSON_AddBoolToObject(object, "up", c->up);
    cJSON_AddNumberToObject(object, "seconds", c->seconds);
    return object;
}

static void add_known_connection(cJSON *to, const char *key, const control_message_connection_t *c)
{
    if (c->known) add_text(add_connection(to, key, c), "error", c->error);
    else cJSON_AddNullToObject(to, key);
}

char *control_message_write_network(const control_message_network_t *network)
{
    cJSON *root = cJSON_CreateObject(), *lte = add_connection(root, "lte", &network->lte);
    add_signal(lte, "rssi", network->signal_dbm);
    add_text(lte, "error", network->lte.error);
    add_known_connection(root, "server", &network->server);
    add_known_connection(root, "ntrip", &network->ntrip);
    if (network->wifi.known) {
        cJSON *wifi = cJSON_AddObjectToObject(root, "wifi");
        cJSON_AddBoolToObject(wifi, "up", network->wifi.up);
        cJSON_AddNumberToObject(wifi, "clients", network->clients);
        cJSON_AddBoolToObject(wifi, "link", network->link);
    } else {
        cJSON_AddNullToObject(root, "wifi");
    }
    return print(root);
}

static cJSON *make_point(geometry_point_t p)
{
    char text[40];
    snprintf(text, sizeof text, "[%.4g,%.4g]", p.x, p.y);
    return cJSON_CreateRaw(text);
}

char *control_message_write_geometry(void)
{
    if (geometry_init() != ESP_OK) return NULL;
    const geometry_t *geometry = geometry_get();
    cJSON *root = cJSON_CreateObject();
    cJSON *outline = cJSON_AddArrayToObject(root, "outline");
    for (int i = 0; i < GEOMETRY_OUTLINE; i++) cJSON_AddItemToArray(outline, make_point(geometry->outline[i]));
    cJSON *wheels = cJSON_AddObjectToObject(root, "wheels");
    add_number(wheels, "track_width", geometry->track_width);
    add_number(wheels, "diameter", geometry->wheel_diameter);
    add_number(wheels, "width", geometry->wheel_width);
    cJSON_AddItemToObject(root, "antenna", make_point(geometry->antenna));
    cJSON *blade = cJSON_CreateObject();
    cJSON_AddItemToObject(blade, "centre", make_point(geometry->blade));
    add_number(blade, "diameter", geometry->blade_diameter);
    cJSON_AddItemToArray(cJSON_AddArrayToObject(root, "blades"), blade);
    add_number(root, "cut_width", geometry->cut_width);
    return print(root);
}

static void add_update(cJSON *root, const control_message_update_t *update)
{
    cJSON *object = cJSON_AddObjectToObject(root, "result");
    cJSON_AddStringToObject(object, "version", update->version);
    add_text(object, "previous", update->previous);
    cJSON_AddStringToObject(object, "partition", update->partition);
}

char *control_message_write_level(int level, unsigned seconds)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "level", control_message_level(level));
    if (seconds) cJSON_AddNumberToObject(root, "seconds", seconds);
    else cJSON_AddNullToObject(root, "seconds");
    return print(root);
}

char *control_message_write_budget(unsigned budget, unsigned used)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "budget", budget);
    cJSON_AddNumberToObject(root, "used", used);
    return print(root);
}

static char *finish(cJSON *root, double time)
{
    char number[24];
    snprintf(number, sizeof number, "%.3f", time);
    if (time > 0) cJSON_AddRawToObject(root, "time", number);
    else cJSON_AddNullToObject(root, "time");
    return print(root);
}

char *control_message_write_ack(const control_message_command_t *command, const char *error, const char *text, control_message_result_t result, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "id", command->id);
    cJSON_AddStringToObject(root, "cmd", command->cmd);
    cJSON_AddBoolToObject(root, "ok", !error);
    cJSON_AddStringToObject(root, "state", error ? "failed" : result.accepted ? "accepted" : "done");
    if (error) cJSON_AddStringToObject(root, "error", error);
    if (error && text) cJSON_AddStringToObject(root, "message", text);
    if (result.limits) add_limits(root, "result", result.limits);
    if (result.key) cJSON_AddNumberToObject(cJSON_AddObjectToObject(root, "result"), result.key, result.number);
    if (result.update) add_update(root, result.update);
    if (result.json) cJSON_AddRawToObject(root, "result", result.json);
    return finish(root, time);
}

char *control_message_write_state(const control_message_state_t *state, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "protocol", "0.7");
    cJSON_AddNumberToObject(root, "boot", state->boot);
    cJSON_AddStringToObject(root, "firmware", state->firmware);
    add_text(root, "previous", state->previous);
    cJSON_AddStringToObject(root, "partition", state->partition);
    cJSON_AddStringToObject(root, "mode", state->mode);
    add_text(root, "control", state->control);
    cJSON_AddNullToObject(root, "paused");
    cJSON_AddNullToObject(root, "path");
    cJSON_AddNullToObject(root, "recording");
    if (state->fault) {
        cJSON *fault = cJSON_AddObjectToObject(root, "fault");
        cJSON_AddStringToObject(fault, "code", state->fault);
        cJSON_AddStringToObject(fault, "message", state->fault_text);
    } else {
        cJSON_AddNullToObject(root, "fault");
    }
    add_limits(root, "speed_limit", state->limit);
    if (state->cert_until) cJSON_AddNumberToObject(root, "cert_until", state->cert_until);
    else cJSON_AddNullToObject(root, "cert_until");
    return finish(root, time);
}

char *control_message_write_event(uint32_t boot, unsigned seq, const control_message_event_t *event, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "boot", boot);
    cJSON_AddNumberToObject(root, "seq", seq);
    cJSON_AddStringToObject(root, "event", event->event);
    if (event->code) cJSON_AddStringToObject(root, "code", event->code);
    if (event->text) cJSON_AddStringToObject(root, "message", event->text);
    if (event->firmware) cJSON_AddStringToObject(root, "firmware", event->firmware);
    if (event->reason) cJSON_AddStringToObject(root, "reason", event->reason);
    if (event->fix) cJSON_AddStringToObject(root, "fix", event->fix);
    return finish(root, time);
}
