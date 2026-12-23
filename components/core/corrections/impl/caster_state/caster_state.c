#include "caster_state.h"

#define SECOND 1000000LL
/* An NTRIP server can block a client that connects too often. */
#define WAIT_FIRST_S 10
#define WAIT_MAX_S 300
#define REFUSED_FIRST_S 600
#define REFUSED_MAX_S 3600
#define STABLE_S 120

bool caster_state_is_due(const caster_state_t *s, int64_t now_us) { return now_us >= s->next_us; }

void caster_state_hear(caster_state_t *s, int64_t now_us)
{
    if (!s->since_us) s->since_us = now_us;
}

void caster_state_end(caster_state_t *s, bool refused, int64_t now_us)
{
    const int first = refused ? REFUSED_FIRST_S : WAIT_FIRST_S, max = refused ? REFUSED_MAX_S : WAIT_MAX_S;
    if (s->wait_s < first || (s->since_us && now_us - s->since_us >= STABLE_S * SECOND)) s->wait_s = first;
    if (s->wait_s > max) s->wait_s = max;
    s->next_us = now_us + s->wait_s * SECOND;
    s->wait_s = s->wait_s * 2 < max ? s->wait_s * 2 : max;
    s->since_us = 0;
}
