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
    CONTROL_MESSAGE_STATUS,
    CONTROL_MESSAGE_TASKS,
    CONTROL_MESSAGE_MEMORY,
    CONTROL_MESSAGE_NETWORK,
    CONTROL_MESSAGE_GEOMETRY,
    CONTROL_MESSAGE_RESTART,
    CONTROL_MESSAGE_NTRIP_SET,
    CONTROL_MESSAGE_NTRIP_CLEAR,
    CONTROL_MESSAGE_MONITOR_START,
    CONTROL_MESSAGE_MONITOR_STOP,
    CONTROL_MESSAGE_LOG_LEVEL,
    CONTROL_MESSAGE_OTA
} control_message_kind_t;

enum { CONTROL_MESSAGE_IN_IDLE = 1, CONTROL_MESSAGE_IN_MANUAL = 2, CONTROL_MESSAGE_IN_FAULT = 4 };

/* Who can send a command, and when: wiki Mower-Protocol, sections 5.1 and 8 */
typedef struct {
    enum { CONTROL_MESSAGE_EACH_SIDE, CONTROL_MESSAGE_ONLY_SERVER, CONTROL_MESSAGE_ONLY_LINK } sides;
    unsigned modes;       /* of CONTROL_MESSAGE_IN_... */
    bool without_control; /* also from the side that is not in control */
} control_message_rule_t;

#define CONTROL_MESSAGE_CASTER_TEXT 65 /* with the zero at the end */

typedef struct {
    char host[CONTROL_MESSAGE_CASTER_TEXT], mountpoint[CONTROL_MESSAGE_CASTER_TEXT], user[CONTROL_MESSAGE_CASTER_TEXT], password[CONTROL_MESSAGE_CASTER_TEXT];
    unsigned port;
} control_message_caster_t;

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
    /* The next two can hold a secret: never print them. control_message_free_command wipes them */
    char *data;                       /* of cert, or the list of metrics of monitor_start, or NULL */
    control_message_caster_t *caster; /* of ntrip_set, or NULL */
    char session[65]; /* of the monitor commands. Empty: all */
    int level;        /* of log_level: 1 for error, to 4 for debug */
    unsigned seconds; /* 0: no end */
    int rate;
    float hold;
} control_message_command_t;

typedef struct { const char *version, *previous, *partition; } control_message_update_t;

/* limits, or a key with its number, or JSON, or an update, or nothing */
typedef struct {
    const float *limits;
    const char *key;
    uint32_t number;
    char *json; /* the condition of the mower, from one of the functions below. The caller frees it */
    const control_message_update_t *update;
    bool accepted; /* the final ack comes later */
} control_message_result_t;

/* A field that is NULL is not in the message. */
typedef struct {
    const char *event;
    const char *code, *text; /* of a fault */
    const char *firmware, *reason;
    const char *fix;
} control_message_event_t;

typedef enum { CONTROL_MESSAGE_NOT_ASKED, CONTROL_MESSAGE_SILENT, CONTROL_MESSAGE_ANSWERS } control_message_part_t;

typedef struct {
    uint32_t uptime; /* s */
    const char *reset;
    bool clock;
    float temperature, load[2]; /* NAN: unknown */
    const char *gateway;        /* its version, or NULL */
    const char *log_level;
    bool crash_report;
    control_message_part_t motors, gnss, gateway_board, modem, wifi;
} control_message_status_t;

typedef struct {
    const char *name; /* at most 15 characters, and none that JSON must escape */
    int core;         /* negative: both */
    unsigned priority;
    float cpu;
    uint32_t stack_free;
} control_message_task_t;

typedef struct {
    uint32_t total, free, min_free, largest;
} control_message_heap_t;

typedef struct {
    bool known;
    bool up;
    uint32_t seconds;
    const char *error; /* NULL: none */
} control_message_connection_t;

typedef struct {
    control_message_connection_t lte, server, ntrip, wifi; /* no seconds and no error of wifi */
    int signal_dbm;                                        /* 0: not known */
    int clients;
    bool link;
} control_message_network_t;

typedef struct {
    double seq;
    double time; /* 0: none */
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

void control_message_read_command(const char *json, control_message_command_t *out);

void control_message_free_command(control_message_command_t *command);

bool control_message_read_setpoint(const char *json, control_message_setpoint_t *out);

/* The results of the commands that read something. The caller frees the texts. NULL without memory. */
char *control_message_write_status(const control_message_status_t *status);

char *control_message_write_tasks(unsigned count, const control_message_task_t *tasks, unsigned listed);

char *control_message_write_memory(const control_message_heap_t *internal, const control_message_heap_t *external, float settings, float identity);

char *control_message_write_network(const control_message_network_t *network);

char *control_message_write_geometry(void);

/* The caller frees the texts. NULL without memory. time is Unix time, or 0 while the clock is not set. */
char *control_message_write_ack(const control_message_command_t *command, const char *error, const char *text, control_message_result_t result, double time);

char *control_message_write_state(const control_message_state_t *state, double time);

char *control_message_write_event(uint32_t boot, unsigned seq, const control_message_event_t *event, double time);

/* level: 1 for error, to 4 for debug */
const char *control_message_level(int level);

/* The result of log_level. The caller frees it. seconds 0: no end */
char *control_message_write_level(int level, unsigned seconds);

/* Values per second. The caller frees it. */
char *control_message_write_budget(unsigned budget, unsigned used);

#ifdef __cplusplus
}
#endif
