#include "log_filter.h"
#include <ctype.h>
#include <stdbool.h>
#include <string.h>

#define MARK "***"
#define MIN_SECRET 4
#define LONG_RUN 32 /* 24 bytes as base64, 16 bytes as hex */
#define NUMBER 14   /* IMEI and IMSI have 15 digits, ICCID has 19 or 20 */
#define PAIRS 6     /* bytes as hex, one after the other */
#define DIGITS "0123456789"
#define CODE_LETTERS "BCDFGHJKLMNPQRSTVWXZ" /* of a one-time code */

/* Before = or :, in any case */
static const char *const s_name[] = {"password", "passwd", "passphrase", "pass", "pwd", "psk", "secret", "token", "key", "device_code",
                                     "user", "username", "login", "imei", "imsi", "iccid"};
static const char s_whole_line[] = "authorization";

/* Returns the place after the mark. */
static char *cut(char *from, char *to)
{
    const size_t mark = to - from < (int)strlen(MARK) ? (size_t)(to - from) : strlen(MARK);
    memcpy(from, MARK, mark);
    memmove(from + mark, to, strlen(to) + 1);
    return from + mark;
}

static bool is_same(const char *text, const char *name)
{
    size_t i = 0;
    while (name[i] && tolower((unsigned char)text[i]) == name[i]) i++;
    return !name[i];
}

/* The value after a name: ="value", : value, ":"value". NULL: no value */
static char *find_value(char *c)
{
    c += strspn(c, "\"'\\");
    c += strspn(c, " ");
    if (*c != '=' && *c != ':') return NULL;
    c++;
    c += strspn(c, " ");
    return *c ? c : NULL;
}

static char *find_end(char *value)
{
    char *start = value + strspn(value, "\\"), *end = *start == '"' || *start == '\'' ? strchr(start + 1, *start) : NULL;
    return end ? end + 1 : value + strcspn(value, " \t\r\n");
}

static void clean_named(char *text)
{
    for (char *c = text; *c; c++) {
        if (is_same(c, s_whole_line)) {
            char *value = find_value(c + strlen(s_whole_line));
            if (value) cut(value, value + strlen(value));
        }
        for (size_t i = 0; i < sizeof s_name / sizeof *s_name; i++) {
            char *value = is_same(c, s_name[i]) ? find_value(c + strlen(s_name[i])) : NULL;
            if (value) cut(value, find_end(value));
        }
    }
}

/* scheme://user:password@host */
static void clean_address(char *text)
{
    for (char *c = text; (c = strstr(c, "://")); ) {
        c += 3;
        char *end = c + strcspn(c, "/@ ");
        if (*end == '@') c = cut(c, end);
    }
}

static bool looks_random(const char *run, size_t length)
{
    bool digit = false, upper = false, lower = false;
    for (size_t i = 0; i < length; i++) {
        digit |= isdigit((unsigned char)run[i]) != 0;
        upper |= isupper((unsigned char)run[i]) != 0;
        lower |= islower((unsigned char)run[i]) != 0;
    }
    return digit || (upper && lower);
}

static size_t find_run(const char *c)
{
    size_t length = 0;
    while (isalnum((unsigned char)c[length]) || (c[length] && strchr("+/_-", c[length]))) length++;
    return length >= LONG_RUN && looks_random(c, length) ? length + strspn(c + length, "=") : 0;
}

static size_t find_number(const char *c)
{
    const size_t length = strspn(c, DIGITS);
    return length >= NUMBER && !isalnum((unsigned char)c[length]) ? length : 0;
}

static size_t find_code(const char *c)
{
    return strspn(c, CODE_LETTERS) == 4 && c[4] == '-' && strspn(c + 5, CODE_LETTERS) == 4 && !isalnum((unsigned char)c[9]) ? 9 : 0;
}

/* 30:7D:FE, 30 7d fe, 0x30, 0x7d */
static size_t find_bytes(const char *c)
{
    const char *next = c, *end = c;
    int pairs = 0;
    for (;; pairs++) {
        if (next[0] == '0' && (next[1] == 'x' || next[1] == 'X')) next += 2;
        if (!isxdigit((unsigned char)next[0]) || !isxdigit((unsigned char)next[1]) || isalnum((unsigned char)next[2])) break;
        end = next + 2;
        next = end + strspn(end, " :,-");
        if (next == end) next = ""; /* the last one */
    }
    return pairs >= PAIRS ? (size_t)(end - c) : 0;
}

static size_t find_ip(const char *c)
{
    const char *end = c;
    for (int i = 0; i < 4; i++) {
        const size_t digits = strspn(end, DIGITS);
        if (!digits || digits > 3 || (i < 3 && end[digits] != '.')) return 0;
        end += digits + (i < 3);
    }
    return *end == '.' && isdigit((unsigned char)end[1]) ? 0 : (size_t)(end - c);
}

void log_filter_clean(char *text, const char *const *secrets, unsigned count)
{
    static size_t (*const find[])(const char *) = {find_run, find_number, find_code, find_bytes, find_ip};
    for (unsigned i = 0; i < count; i++) {
        const size_t length = secrets[i] ? strlen(secrets[i]) : 0;
        for (char *c = text; length >= MIN_SECRET && (c = strstr(c, secrets[i])); ) c = cut(c, c + length);
    }
    char *pem = strstr(text, "-----BEGIN");
    if (pem) cut(pem, pem + strlen(pem));
    clean_named(text);
    clean_address(text);
    for (char *c = text; *c; c++) {
        if (c > text && (isalnum((unsigned char)c[-1]) || c[-1] == '.')) continue;
        for (size_t i = 0; i < sizeof find / sizeof *find; i++) {
            const size_t length = find[i](c);
            if (length) cut(c, c + length);
        }
    }
}
