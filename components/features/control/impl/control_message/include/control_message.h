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
    CONTROL_MESSAGE_CERT,
    CONTROL_MESSAGE_NETWORK,
    CONTROL_MESSAGE_RESTART,
    CONTROL_MESSAGE_OTA
} control_message_kind_t;

enum { CONTROL_MESSAGE_IN_IDLE = 1, CONTROL_MESSAGE_IN_MANUAL = 2, CONTROL_MESSAGE_IN_FAULT = 4 };

/* Who can send a command, and when: wiki Mower-Protocol, sections 5.1 and 8 */
typedef struct {
    enum { CONTROL_MESSAGE_EACH_SIDE, CONTROL_MESSAGE_ONLY_SERVER, CONTROL_MESSAGE_ONLY_LINK } sides;
    unsigned modes;       /* of CONTROL_MESSAGE_IN_... */
    bool without_control; /* also from the side that is not in control */
} control_message_rule_t;

typedef struct {
    control_message_kind_t kind;
    control_message_rule_t rule; /* also if a parameter is bad */
    char id[65]; /* empty if the command has no valid one */
    char cmd[32];
    double expires_at; /* 0: never */
    bool on;
    float rpm; /* of blade, with on */
    enum { CONTROL_MESSAGE_KEEP, CONTROL_MESSAGE_SET, CONTROL_MESSAGE_DEFAULT } change[CONTROL_MESSAGE_LIMITS];
    float limit[CONTROL_MESSAGE_LIMITS];
    int part, parts;
    char version[32], file[129]; /* of ota */
    uint32_t size;               /* 0: not told */
    char *data; /* of cert, or NULL. The caller frees it. It can hold a private key: never print it */
} control_message_command_t;

typedef struct {
    bool up;
    uint32_t seconds;
    int signal_dbm;    /* 0: not known */
    const char *error; /* NULL: none */
} control_message_lte_t;

typedef struct { const char *version, *previous, *partition; } control_message_update_t;

/* limits, or a key with its number, or the internet connection, or an update, or nothing */
typedef struct {
    const float *limits;
    const char *key;
    uint32_t number;
    const control_message_lte_t *lte;
    const control_message_update_t *update;
    bool accepted; /* the final ack comes later */
} control_message_result_t;

typedef struct {
    double seq;
    float forward, turn;
} control_message_setpoint_t;

typedef struct {
    uint32_t boot;
    const char *firmware;
    const char *previous; /* NULL: none */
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
    int signal_dbm; /* 0: not known */
} control_message_telemetry_t;

void control_message_read_command(const char *json, control_message_command_t *out);

bool control_message_read_setpoint(const char *json, control_message_setpoint_t *out);

/* The caller frees the texts. NULL without memory. time is Unix time, or 0 while the clock is not set. */
char *control_message_write_ack(const control_message_command_t *command, const char *error, const char *text, control_message_result_t result, double time);

char *control_message_write_state(const control_message_state_t *state, double time);

char *control_message_write_telemetry(const control_message_telemetry_t *telemetry, double time);

/* code and text of a fault, or NULL. */
char *control_message_write_event(uint32_t boot, unsigned seq, const char *event, const char *code, const char *text, double time);

#ifdef __cplusplus
}
#endif
