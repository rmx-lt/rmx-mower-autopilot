#include "control_message.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

#define ID_CHARACTERS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
#define FILE_CHARACTERS ID_CHARACTERS "."
#define MAX_PARTS 8
#define MAX_PART 2048
#define MAX_RPM 3000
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
    {"network", CONTROL_MESSAGE_NETWORK, {CONTROL_MESSAGE_EACH_SIDE, ANY, true}, NULL},
    {"restart", CONTROL_MESSAGE_RESTART, {CONTROL_MESSAGE_EACH_SIDE, IDLE | FAULT, false}, NULL},
    {"ota", CONTROL_MESSAGE_OTA, {CONTROL_MESSAGE_ONLY_SERVER, IDLE, false}, read_update},
};

static control_message_kind_t read_kind(const cJSON *root, control_message_command_t *out)
{
    const char *id = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "id"));
    const size_t length = id ? strlen(id) : 0;
    if (!length || length >= sizeof out->id || strspn(id, ID_CHARACTERS) != length) return CONTROL_MESSAGE_BAD;
    memcpy(out->id, id, length + 1);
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

bool control_message_read_setpoint(const char *json, control_message_setpoint_t *out)
{
    cJSON *root = cJSON_Parse(json);
    const cJSON *seq = cJSON_GetObjectItemCaseSensitive(root, "seq"), *v = cJSON_GetObjectItemCaseSensitive(root, "v"),
                *w = cJSON_GetObjectItemCaseSensitive(root, "w");
    const bool valid = cJSON_IsNumber(seq) && cJSON_IsNumber(v) && cJSON_IsNumber(w);
    if (valid) *out = (control_message_setpoint_t){seq->valuedouble, v->valuedouble, w->valuedouble};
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

static void add_position(cJSON *metrics, const control_message_position_t *p)
{
    add_decimals(metrics, "position.lat", p->latitude, 8);
    add_decimals(metrics, "position.lon", p->longitude, 8);
    add_decimals(metrics, "position.heading", p->heading, 1);
    add_decimals(metrics, "position.alt", p->height, 3);
    add_decimals(metrics, "position.speed", p->speed, 2);
    add_decimals(metrics, "gnss.fix", p->fix < 0 ? NAN : p->fix, 0);
    add_decimals(metrics, "gnss.sats", p->satellites < 0 ? NAN : p->satellites, 0);
    add_decimals(metrics, "gnss.accuracy", p->accuracy, 3);
    add_decimals(metrics, "gnss.correction_age", p->correction_age, 1);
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

/* The parts that this firmware does not know yet are null. */
static void add_network(cJSON *root, const control_message_lte_t *lte)
{
    cJSON *network = cJSON_AddObjectToObject(root, "result"), *object = cJSON_AddObjectToObject(network, "lte");
    cJSON_AddBoolToObject(object, "up", lte->up);
    cJSON_AddNumberToObject(object, "seconds", lte->seconds);
    add_signal(object, "rssi", lte->signal_dbm);
    add_text(object, "error", lte->error);
    cJSON_AddNullToObject(network, "server");
    cJSON_AddNullToObject(network, "ntrip");
    cJSON_AddNullToObject(network, "wifi");
}

static void add_update(cJSON *root, const control_message_update_t *update)
{
    cJSON *object = cJSON_AddObjectToObject(root, "result");
    cJSON_AddStringToObject(object, "version", update->version);
    add_text(object, "previous", update->previous);
    cJSON_AddStringToObject(object, "partition", update->partition);
}

static char *finish(cJSON *root, double time)
{
    char number[24];
    snprintf(number, sizeof number, "%.3f", time);
    if (time > 0) cJSON_AddRawToObject(root, "time", number);
    else cJSON_AddNullToObject(root, "time");
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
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
    if (result.lte) add_network(root, result.lte);
    if (result.update) add_update(root, result.update);
    return finish(root, time);
}

char *control_message_write_state(const control_message_state_t *state, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "protocol", "0.4");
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

char *control_message_write_telemetry(const control_message_telemetry_t *t, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "boot", t->boot);
    cJSON *metrics = cJSON_AddObjectToObject(root, "metrics");
    add_position(metrics, &t->position);
    add_number(metrics, "battery.v", t->volts);
    add_number(metrics, "battery.pct", t->level);
    add_number(metrics, "drive.left.speed", t->speed[0]);
    add_number(metrics, "drive.right.speed", t->speed[1]);
    add_number(metrics, "drive.left.rpm", t->rpm[0]);
    add_number(metrics, "drive.right.rpm", t->rpm[1]);
    cJSON_AddBoolToObject(metrics, "blade.on", t->blade);
    add_number(metrics, "blade.rpm", t->rpm[2]);
    add_signal(metrics, "signal.rssi", t->signal_dbm);
    return finish(root, time);
}

char *control_message_write_event(uint32_t boot, unsigned seq, const char *event, const char *code, const char *text, double time)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "boot", boot);
    cJSON_AddNumberToObject(root, "seq", seq);
    cJSON_AddStringToObject(root, "event", event);
    if (code) cJSON_AddStringToObject(root, "code", code);
    if (text) cJSON_AddStringToObject(root, "message", text);
    return finish(root, time);
}
