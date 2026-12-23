#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* NTRIP version 1, and the frames of RTCM 3 */

typedef enum {
    CASTER_MESSAGE_PART,       /* the rest of the answer is missing */
    CASTER_MESSAGE_STREAM,     /* the corrections follow */
    CASTER_MESSAGE_LOGIN,      /* the server refuses the login */
    CASTER_MESSAGE_MOUNTPOINT, /* the server does not know the mount point */
    CASTER_MESSAGE_OTHER,      /* any other answer */
} caster_message_answer_t;

/* The texts have no control characters, and gga ends with CR LF. An empty user: no login. The request holds the password: never print it.
 * Returns its size, 0 if it does not fit. */
size_t caster_message_write_request(char *out, size_t size, const char *host, unsigned port, const char *mountpoint, const char *user,
                                    const char *password, const char *gga);

#define CASTER_MESSAGE_LOGIN_SIZE 173 /* for two texts of 64 characters */

/* Base64 of user:password, as the request holds it. */
void caster_message_write_login(char *out, size_t size, const char *user, const char *password);

/* end: where the stream starts, only for CASTER_MESSAGE_STREAM. An answer of more than 1024 bytes is CASTER_MESSAGE_OTHER. */
caster_message_answer_t caster_message_read_answer(const char *data, size_t size, size_t *end);

#define CASTER_MESSAGE_CORRECTION 1029 /* the longest one */

/* Finds the first whole and undamaged correction. Returns its size, 0: none yet. skip: the bytes before it, which are of no use. */
size_t caster_message_find_correction(const uint8_t *data, size_t size, size_t *skip);

#ifdef __cplusplus
}
#endif
