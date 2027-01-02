#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "test_command.h"

static const struct {
    const char *word;
    test_command_kind_t kind;
    bool name;
    int values;
} s_commands[] = {
    {"help", TEST_COMMAND_HELP, false, 0},     {"status", TEST_COMMAND_STATUS, false, 0},
    {"position", TEST_COMMAND_POSITION, false, 0},
    {"stop", TEST_COMMAND_STOP, false, 0},     {"run", TEST_COMMAND_RUN, true, 0},
    {"button", TEST_COMMAND_BUTTON, true, 0},  {"duty", TEST_COMMAND_DUTY, false, 4},
    {"drive", TEST_COMMAND_DRIVE, false, 4},   {"settings", TEST_COMMAND_SETTINGS, false, 0},
    {"set", TEST_COMMAND_SET, true, 1},        {"log", TEST_COMMAND_LOG, false, 0},
    {"wifi", TEST_COMMAND_WIFI, true, 0},
    {"modem", TEST_COMMAND_MODEM, false, 0},   {"internet", TEST_COMMAND_INTERNET, true, 0},
    {"outputs", TEST_COMMAND_OUTPUTS, true, 0},
    {"crash", TEST_COMMAND_CRASH, false, 0},   {"bus", TEST_COMMAND_BUS, false, 0},
    {"silence", TEST_COMMAND_SILENCE, false, 1},
};

/* Copies the next word and returns the rest of the line. An empty word means that the line ended. */
static const char *next(const char *line, char *word, size_t size)
{
    line += strspn(line, " \t");
    const size_t length = strcspn(line, " \t");
    const size_t kept = length < size ? length : 0; /* a word that does not fit is no valid word */
    memcpy(word, line, kept);
    word[kept] = 0;
    return line + length;
}

test_command_t test_command_parse(const char *line)
{
    const test_command_t invalid = {.kind = TEST_COMMAND_INVALID};
    test_command_t out = invalid;
    char word[24];
    line = next(line, word, sizeof word);
    for (size_t i = 0; i < sizeof s_commands / sizeof *s_commands; i++) {
        if (strcmp(word, s_commands[i].word) != 0) continue;
        if (s_commands[i].name) {
            line = next(line, out.name, sizeof out.name);
            if (!out.name[0]) return invalid;
        }
        for (int v = 0; v < s_commands[i].values; v++) {
            line = next(line, word, sizeof word);
            char *end;
            out.value[v] = strtof(word, &end);
            if (!word[0] || *end || !isfinite(out.value[v])) return invalid;
        }
        if (line[strspn(line, " \t")]) return invalid;
        out.kind = s_commands[i].kind;
        return out;
    }
    return invalid;
}
