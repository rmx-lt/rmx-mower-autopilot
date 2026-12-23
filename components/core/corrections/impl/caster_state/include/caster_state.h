#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All zero at the start and after a new login: the first connection is due at once. */
typedef struct {
    int64_t next_us;
    int64_t since_us; /* of the corrections. 0: none on this connection */
    int wait_s;
} caster_state_t;

bool caster_state_is_due(const caster_state_t *s, int64_t now_us);

/* A correction arrived. */
void caster_state_hear(caster_state_t *s, int64_t now_us);

/* The connection ended, or it did not open. refused: the server does not take the login or the mount point. */
void caster_state_end(caster_state_t *s, bool refused, int64_t now_us);

#ifdef __cplusplus
}
#endif
