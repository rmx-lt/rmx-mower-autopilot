#include "caster_message.h"
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ANSWER_MAX 1024

typedef struct {
    char *out;
    size_t room, size;
    bool full;
} writer_t;

static void add(writer_t *w, const char *format, ...)
{
    if (w->full) return;
    va_list values;
    va_start(values, format);
    const int length = vsnprintf(w->out + w->size, w->room - w->size, format, values);
    va_end(values);
    if (length < 0 || (size_t)length >= w->room - w->size) w->full = true;
    else w->size += length;
}

/* Base64 of user:password, without a second copy of the password */
static void add_login(writer_t *w, const char *user, const char *password)
{
    static const char letter[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const size_t first = strlen(user), size = first + 1 + strlen(password);
    for (size_t i = 0; i < size; i += 3) {
        uint32_t bits = 0;
        for (size_t j = i; j < i + 3; j++) {
            bits = bits << 8 | (uint8_t)(j < first ? user[j] : j == first ? ':' : j < size ? password[j - first - 1] : 0);
        }
        add(w, "%c%c%c%c", letter[bits >> 18], letter[bits >> 12 & 63], i + 1 < size ? letter[bits >> 6 & 63] : '=', i + 2 < size ? letter[bits & 63] : '=');
    }
}

void caster_message_write_login(char *out, size_t size, const char *user, const char *password)
{
    writer_t w = {.out = out, .room = size};
    add_login(&w, user, password);
}

size_t caster_message_write_request(char *out, size_t size, const char *host, unsigned port, const char *mountpoint, const char *user,
                                    const char *password, const char *gga)
{
    writer_t w = {.out = out, .room = size};
    add(&w, "GET /%s HTTP/1.0\r\nHost: %s:%u\r\nUser-Agent: NTRIP rmx-mower/1.0\r\n", mountpoint, host, port);
    if (user[0]) {
        add(&w, "Authorization: Basic ");
        add_login(&w, user, password);
        add(&w, "\r\n");
    }
    add(&w, "\r\n%s", gga);
    return w.full ? 0 : w.size;
}

static const char *find(const char *data, size_t size, const char *text)
{
    const size_t length = strlen(text);
    for (size_t i = 0; i + length <= size; i++) if (memcmp(data + i, text, length) == 0) return data + i;
    return NULL;
}

caster_message_answer_t caster_message_read_answer(const char *data, size_t size, size_t *end)
{
    const caster_message_answer_t part = size > ANSWER_MAX ? CASTER_MESSAGE_OTHER : CASTER_MESSAGE_PART;
    const char *const line_end = memchr(data, '\n', size);
    if (!line_end) return part;
    char line[80];
    snprintf(line, sizeof line, "%.*s", (int)(line_end - data), data);
    if (strncmp(line, "SOURCETABLE", 11) == 0) return CASTER_MESSAGE_MOUNTPOINT; /* it lists what it knows */
    if (strncmp(line, "ERROR", 5) == 0 && strstr(line, "assword")) return CASTER_MESSAGE_LOGIN;
    const bool old = strncmp(line, "ICY ", 4) == 0;
    const char *const code = strchr(line, ' ');
    if (!code || !(old || strncmp(line, "HTTP/1.", 7) == 0)) return CASTER_MESSAGE_OTHER;
    switch (atoi(code)) {
    case 200: break;
    case 401:
    case 403: return CASTER_MESSAGE_LOGIN;
    case 404: return CASTER_MESSAGE_MOUNTPOINT;
    default: return CASTER_MESSAGE_OTHER;
    }
    const char *const header_end = old ? line_end : find(data, size, "\r\n\r\n");
    if (!header_end) return part;
    if (find(data, header_end - data, "gnss/sourcetable")) return CASTER_MESSAGE_MOUNTPOINT;
    *end = header_end - data + (old ? 1 : 4);
    return CASTER_MESSAGE_STREAM;
}

/* CRC-24Q */
static uint32_t checksum(const uint8_t *data, size_t size)
{
    uint32_t crc = 0;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint32_t)data[i] << 16;
        for (int bit = 0; bit < 8; bit++) crc = crc << 1 ^ (crc & 0x800000 ? 0x1864CFB : 0);
    }
    return crc & 0xFFFFFF;
}

size_t caster_message_find_correction(const uint8_t *data, size_t size, size_t *skip)
{
    size_t at = 0;
    for (; at < size; at++) {
        const uint8_t *const from = data + at;
        const size_t left = size - at;
        if (from[0] != 0xD3 || (left > 1 && from[1] > 3)) continue;
        if (left < 3) break;
        const size_t body = 3 + (from[1] << 8 | from[2]);
        if (left < body + 3) break;
        if (checksum(from, body) != (uint32_t)(from[body] << 16 | from[body + 1] << 8 | from[body + 2])) continue;
        *skip = at;
        return body + 3;
    }
    *skip = at;
    return 0;
}
