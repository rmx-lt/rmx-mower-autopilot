#pragma once
/* The MQTT broker and the server behind it: wiki Mower-Protocol, Topics and Server link. It stops the test after something that the contract forbids. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

extern bool sim_broker_answers;
extern bool sim_broker_refuses; /* the login certificate, with an alert, or with a reset that hides the alert */
extern bool sim_broker_false;   /* its own certificate is not good, and it ends the login too */
extern bool sim_broker_server;  /* the server is online */
extern int sim_broker_restarts; /* the server is offline and online again at once, this many times */
extern bool sim_broker_kick;    /* a second mower with the same name logs in */
extern int sim_broker_lost_answers; /* so many answers to commands do not arrive */
extern int sim_broker_cut_events;    /* so many events arrive, and the connection ends before the confirmation */
extern int sim_broker_logins, sim_broker_refusals, sim_broker_states;

bool sim_broker_has_mower(void);
bool sim_broker_logs_in(void); /* the login runs */
const char *sim_broker_name(void);   /* of the last login */
const char *sim_broker_status(void); /* the kept message */
const char *sim_broker_state(void);  /* the kept message */
const char *sim_broker_part(const char *name); /* the kept part of the catalogue, or NULL */
extern int sim_broker_parts;                   /* so many parts came */
extern int sim_broker_telemetry_bytes;         /* the MQTT packets of the telemetry */
const char *sim_broker_telemetry(void);        /* since the last call of sim_broker_clear_telemetry */
void sim_broker_clear_telemetry(void);

/* The events that the server keeps: it drops one with a boot and a number that it has. One per line */
const char *sim_broker_events(void);
extern int sim_broker_event_copies; /* all that came */

const char *sim_broker_log(void); /* the messages with log lines, one per line. A message can come twice */
void sim_broker_clear_log(void);

const char *sim_broker_samples(void); /* the messages of the streams since the last clear, one per line */
void sim_broker_clear_samples(void);

/* Crash reports. end: crash/req or crash/done */
void sim_broker_crash(const char *end, const char *json);
const char *sim_broker_crash_text(void); /* the messages crash/info and crash/res since the last clear, one per line: "info {...}" */
const uint8_t *sim_broker_chunk(int *size); /* the last one, with its header */
void sim_broker_clear_crash(void);

/* Sends a command. kept: the broker has it from an earlier time. */
void sim_broker_send(const char *json, bool kept);
void sim_broker_drive(const char *json); /* a setpoint */
const char *sim_broker_answers_text(void); /* since the last clear */
void sim_broker_clear(void);

/* The transfer of a firmware: wiki Mower-Protocol, Chunk transfer */
extern bool sim_broker_refuses_files; /* the subscription to fw/chunk */
extern bool sim_broker_refuses_crash; /* the subscription to crash/req */
extern const uint8_t *sim_broker_file; /* what fw/req gets. NULL: an error on fw/res */
extern size_t sim_broker_file_size;
extern int sim_broker_requests, sim_broker_last_part; /* how many, and the last part */
