#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* One TCP connection. */

/* Waits up to 10 s, and for the name of the host. */
bool caster_session_open(const char *host, unsigned port);

/* Waits up to 10 s. False: the connection is lost. */
bool caster_session_send(const char *data, size_t size);

/* Waits up to 500 ms for the first byte. 0: nothing came. -1: the connection is lost. */
int caster_session_receive(void *out, size_t size);

/* Also without an open connection. */
void caster_session_close(void);

#ifdef __cplusplus
}
#endif
