#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The rules for the link to the server: wiki Mower-Protocol, Server link. Start with zeros. */

typedef struct {
    bool open;      /* a login runs, or it worked */
    bool connected; /* logged in to the broker */
    bool subscribed; /* the broker gives every message for the mower */
    bool server;    /* the server says that it is online */
    bool refused;   /* the last login */
    bool tried;
    unsigned links; /* how many times the link started. Two starts within milliseconds are two */
    int64_t changed_us, connected_us, next_us;
    int wait_s;
} server_state_t;

bool server_state_is_up(const server_state_t *s);

/* Up, and every answer of the server comes */
bool server_state_is_ready(const server_state_t *s);

/* Down for 10 s without a break */
bool server_state_is_lost(const server_state_t *s, int64_t now_us);

/* The time for the next login */
bool server_state_is_due(const server_state_t *s, int64_t now_us);

/* The next login does not wait. The waiting time after it goes on growing. */
void server_state_hurry(server_state_t *s);

void server_state_open(server_state_t *s);

void server_state_connect(server_state_t *s, int64_t now_us);

void server_state_subscribe(server_state_t *s);

void server_state_hear(server_state_t *s, bool online, int64_t now_us);

/* A login failed, or the connection ended. Without an open one it does nothing. */
void server_state_end(server_state_t *s, bool refused, int64_t now_us);

#ifdef __cplusplus
}
#endif
