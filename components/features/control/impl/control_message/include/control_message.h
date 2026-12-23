#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CONTROL_MESSAGE_LIMITS 5 /* max, transit, edge, fill, manual */

typedef enum {
    CONTROL_MESSAGE_BAD,
    CONTROL_MESSAGE_UNKNOWN,
    CONTROL_MESSAGE_STOP,
    CONTROL_MESSAGE_MANUAL_START,
    CONTROL_MESSAGE_MANUAL_STOP,
    CONTROL_MESSAGE_BLADE,
    CONTROL_MESSAGE_CLEAR_FAULT,
    CONTROL_MESSAGE_SPEED_LIMIT,
    CONTROL_MESSAGE_CERT
} control_message_kind_t;

typedef struct {
    control_message_kind_t kind;
    char id[65]; /* empty if the command has no valid one */
    char cmd[32];
    bool expires;
    bool on;
    float rpm; /* of blade, with on */
    enum { CONTROL_MESSAGE_KEEP, CONTROL_MESSAGE_SET, CONTROL_MESSAGE_DEFAULT } change[CONTROL_MESSAGE_LIMITS];
    float limit[CONTROL_MESSAGE_LIMITS];
    int part, parts;
    char *data; /* of cert, or NULL. The caller frees it. It can hold a private key: never print it */
} control_message_command_t;

/* limits, or a key with its number, or nothing */
typedef struct {
    const float *limits;
    const char *key;
    uint32_t number;
} control_message_result_t;

typedef struct {
    double seq;
    float forward, turn;
} control_message_setpoint_t;

typedef struct {
    uint32_t boot;
    const char *firmware;
    const char *partition;
    const char *mode;
    const char *control; /* NULL: nobody */
    const char *fault;   /* NULL: none */
    const char *fault_text;
    float limit[CONTROL_MESSAGE_LIMITS];
    uint32_t cert_until; /* 0: no certificate */
} control_message_state_t;

typedef struct {
    double latitude, longitude; /* NAN: unknown, as each float here */
    float heading, height, speed, accuracy, correction_age;
    int fix, satellites; /* negative: unknown */
} control_message_position_t;

typedef struct {
    uint32_t boot;
    control_message_position_t position;
    float volts, level;
    float speed[2]; /* m/s, left and right */
    float rpm[3];   /* left wheel, right wheel, blade */
    bool blade;
} control_message_telemetry_t;

void control_message_read_command(const char *json, control_message_command_t *out);

bool control_message_read_setpoint(const char *json, control_message_setpoint_t *out);

/* The caller frees the texts. NULL without memory. */
char *control_message_write_ack(const control_message_command_t *command, const char *error, const char *text, control_message_result_t result);

char *control_message_write_state(const control_message_state_t *state);

char *control_message_write_telemetry(const control_message_telemetry_t *telemetry);

/* code and text of a fault, or NULL. */
char *control_message_write_event(uint32_t boot, unsigned seq, const char *event, const char *code, const char *text);

#ifdef __cplusplus
}
#endif
