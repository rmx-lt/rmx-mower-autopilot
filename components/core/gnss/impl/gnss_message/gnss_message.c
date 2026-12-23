#include "gnss_message.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* The fields of BESTNAVA after its header: Unicore N4 command manual, table 7-82 */
enum {
    SOLUTION, KIND, LATITUDE, LONGITUDE, HEIGHT, LATITUDE_DEVIATION = 7, LONGITUDE_DEVIATION, CORRECTION_AGE = 11, SATELLITES = 14,
    SPEED_SOLUTION = 21, SPEED_KIND, SPEED = 25, TRACK, NEEDED, SPEED_DEVIATION = 29, FIELDS
};

static const struct {
    const char *name;
    gnss_message_kind_t kind;
} s_kinds[] = {
    {"SINGLE", GNSS_MESSAGE_SINGLE},           {"PPP_CONVERGING", GNSS_MESSAGE_SINGLE}, {"PPP", GNSS_MESSAGE_SINGLE},
    {"PSRDIFF", GNSS_MESSAGE_CODE_CORRECTED},  {"SBAS", GNSS_MESSAGE_CODE_CORRECTED},   {"L1_FLOAT", GNSS_MESSAGE_FLOAT},
    {"IONOFREE_FLOAT", GNSS_MESSAGE_FLOAT},    {"NARROW_FLOAT", GNSS_MESSAGE_FLOAT},    {"L1_INT", GNSS_MESSAGE_FIXED},
    {"WIDE_INT", GNSS_MESSAGE_FIXED},          {"NARROW_INT", GNSS_MESSAGE_FIXED},
};

/* CRC-32 with the start value 0 and no inversion at the end, as the module computes it */
static uint32_t checksum(const char *data, size_t size)
{
    uint32_t crc = 0;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint8_t)data[i];
        for (int bit = 0; bit < 8; bit++) crc = crc >> 1 ^ (crc & 1 ? 0xEDB88320 : 0);
    }
    return crc;
}

static bool number(const char *text, double low, double high, double *out)
{
    char *end;
    *out = strtod(text, &end);
    return end != text && !*end && *out >= low && *out <= high;
}

static bool parse(char *line, size_t size, gnss_message_t *out)
{
    static const char name[] = "BESTNAVA,";
    char *const star = strchr(line, '*');
    if (!star || size - (star - line) != 9 || strspn(star + 1, "0123456789abcdefABCDEF") != 8) return false;
    if (strtoul(star + 1, NULL, 16) != checksum(line, star - line)) return false;
    *star = 0;
    char *next = strchr(line, ';');
    if (strncmp(line, name, sizeof name - 1) != 0 || !next) return false;

    const char *field[FIELDS] = {0};
    for (int i = 0; i < FIELDS; i++) {
        if (!next && i < NEEDED) return false;
        if (!next) break;
        field[i] = ++next;
        next = strchr(next, ',');
        if (next) *next = 0;
    }

    gnss_message_t m = {0};
    double satellites;
    if (!number(field[SATELLITES], 0, 255, &satellites)) return false;
    m.satellites = (unsigned)satellites;
    if (strcmp(field[SOLUTION], "SOL_COMPUTED") == 0) {
        for (size_t i = 0; i < sizeof s_kinds / sizeof *s_kinds; i++) {
            if (strcmp(field[KIND], s_kinds[i].name) == 0) m.kind = s_kinds[i].kind;
        }
    }
    if (m.kind != GNSS_MESSAGE_NONE &&
        !(number(field[LATITUDE], -90, 90, &m.latitude) && number(field[LONGITUDE], -180, 180, &m.longitude) &&
          number(field[HEIGHT], -1e5, 1e5, &m.height) && number(field[LATITUDE_DEVIATION], 0, 1e6, &m.latitude_deviation) &&
          number(field[LONGITUDE_DEVIATION], 0, 1e6, &m.longitude_deviation) && number(field[CORRECTION_AGE], 0, 1e6, &m.correction_age))) {
        return false;
    }
    m.moves_known = strcmp(field[SPEED_SOLUTION], "SOL_COMPUTED") == 0 && strcmp(field[SPEED_KIND], "NONE") != 0;
    if (m.moves_known && !(number(field[SPEED], 0, 1000, &m.speed) && number(field[TRACK], 0, 360, &m.track))) return false;
    m.speed_deviation = INFINITY;
    if (m.moves_known && field[SPEED_DEVIATION] && !number(field[SPEED_DEVIATION], 0, 1e6, &m.speed_deviation)) return false;
    *out = m;
    return true;
}

/* True: this byte ended a line, which is in r->line without its end. */
static bool collect(gnss_message_reader_t *r, char start, char byte)
{
    if (byte == start) { /* also after a message that was cut */
        r->line[0] = 0;
        r->size = 1;
        return false;
    }
    if (!r->size) return false;
    if (byte == '\r' || byte == '\n' || !byte || r->size == sizeof r->line) {
        r->line[r->size - 1] = 0;
        r->size = 0;
        return byte == '\r' || byte == '\n';
    }
    r->line[r->size++ - 1] = byte;
    return false;
}

bool gnss_message_read(gnss_message_reader_t *r, char byte, gnss_message_t *out) { return collect(r, '#', byte) && parse(r->line, strlen(r->line), out); }

static bool is_whole(const char *line, uint8_t sum)
{
    const char *const star = strchr(line, '*');
    if (!star || strspn(star + 1, "0123456789abcdefABCDEF") != 2 || star[3]) return false;
    for (const char *c = line; c < star; c++) sum ^= (uint8_t)*c;
    return strtoul(star + 1, NULL, 16) == sum;
}

/* The fields of GGA after its name: time, latitude, N or S, longitude, E or W, quality */
static bool has_place(const char *line)
{
    if (strlen(line) < 6 || strncmp(line + 2, "GGA,", 4) != 0) return false;
    const char *field = line + 5;
    for (int i = 0; i < 6; i++) {
        field = strchr(field, ',');
        if (!field || *++field == ',') return false;
    }
    return *field >= '1' && *field <= '9';
}

gnss_message_sentence_t gnss_message_read_sentence(gnss_message_reader_t *r, char byte)
{
    if (!collect(r, '$', byte)) return GNSS_MESSAGE_NOTHING;
    /* In its own sentences, the module also counts the $. */
    if (strncmp(r->line, "devicename,", 11) == 0) return is_whole(r->line, '$') ? GNSS_MESSAGE_START : GNSS_MESSAGE_NOTHING;
    return has_place(r->line) && is_whole(r->line, 0) ? GNSS_MESSAGE_GGA : GNSS_MESSAGE_NOTHING;
}
