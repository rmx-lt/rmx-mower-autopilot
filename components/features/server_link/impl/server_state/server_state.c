#include "server_state.h"

#define SECOND 1000000LL
#define LOST_S 10
#define WAIT_FIRST_S 2
#define WAIT_MAX_S 60
#define WAIT_REFUSED_MAX_S 300 /* each try takes a few KB of mobile data */
#define STABLE_S 120 /* longer than WAIT_MAX_S, or two mowers with one name push each other out without a pause */

bool server_state_is_up(const server_state_t *s) { return s->connected && s->server; }

bool server_state_is_ready(const server_state_t *s) { return server_state_is_up(s) && s->subscribed; }

bool server_state_is_lost(const server_state_t *s, int64_t now_us) { return !server_state_is_up(s) && now_us - s->changed_us >= LOST_S * SECOND; }

bool server_state_is_due(const server_state_t *s, int64_t now_us) { return now_us >= s->next_us; }

void server_state_hurry(server_state_t *s) { s->next_us = 0; }

void server_state_open(server_state_t *s) { s->open = true; }

void server_state_connect(server_state_t *s, int64_t now_us)
{
    s->connected = true;
    s->tried = true;
    s->refused = false;
    s->connected_us = now_us;
}

void server_state_subscribe(server_state_t *s) { s->subscribed = s->connected; }

void server_state_hear(server_state_t *s, bool online, int64_t now_us)
{
    if (!s->connected || online == s->server) return;
    s->server = online;
    s->changed_us = now_us;
    if (online) s->links++;
}

void server_state_end(server_state_t *s, bool refused, int64_t now_us)
{
    if (!s->open) return;
    const int max = refused ? WAIT_REFUSED_MAX_S : WAIT_MAX_S;
    if (server_state_is_up(s)) s->changed_us = now_us;
    if (!s->wait_s || (s->connected && now_us - s->connected_us >= STABLE_S * SECOND)) s->wait_s = WAIT_FIRST_S;
    if (s->wait_s > max) s->wait_s = max;
    s->next_us = now_us + s->wait_s * SECOND;
    s->wait_s = s->wait_s * 2 < max ? s->wait_s * 2 : max;
    s->open = s->connected = s->subscribed = s->server = false;
    s->tried = true;
    s->refused = refused;
}
