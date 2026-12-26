#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    TEST_COMMAND_INVALID,
    TEST_COMMAND_HELP,
    TEST_COMMAND_STATUS,
    TEST_COMMAND_POSITION,
    TEST_COMMAND_STOP,
    TEST_COMMAND_RUN,      /* name */
    TEST_COMMAND_BUTTON,   /* name */
    TEST_COMMAND_DUTY,     /* value: left %, right %, blade %, seconds */
    TEST_COMMAND_DRIVE,    /* value: m/s, rad/s, blade %, seconds */
    TEST_COMMAND_SETTINGS,
    TEST_COMMAND_SET,      /* name, value[0] */
    TEST_COMMAND_LOG,
    TEST_COMMAND_WIFI,     /* name: the password */
    TEST_COMMAND_MODEM,
    TEST_COMMAND_INTERNET, /* name: the fault to make */
    TEST_COMMAND_OUTPUTS,  /* name: on or off */
    TEST_COMMAND_CRASH,
    TEST_COMMAND_BUS,
    TEST_COMMAND_SILENCE   /* value: seconds */
} test_command_kind_t;

typedef struct {
    test_command_kind_t kind;
    char name[64];
    float value[4];
} test_command_t;

test_command_t test_command_parse(const char *line);

#ifdef __cplusplus
}
#endif
