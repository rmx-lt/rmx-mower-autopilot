#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BROKER_SESSION_CONNECTED,
    BROKER_SESSION_SERVER_ONLINE,
    BROKER_SESSION_SERVER_OFFLINE,
    BROKER_SESSION_REFUSED, /* the broker ended the login after the mower accepted the certificate of the broker */
    BROKER_SESSION_ENDED,   /* every other end, also of a login */
} broker_session_event_t;

/* Comes from the task of the connection. After REFUSED or ENDED, only broker_session_close is useful. */
typedef void (*broker_session_note_t)(broker_session_event_t event);

/* Starts one login and returns at once. The texts must stay until the first event. False: no memory. */
bool broker_session_open(const char *name, const char *certificate, const char *key, unsigned priority, uint32_t stack_size, broker_session_note_t note);

/* Keeps text on the topic mower/<name>/<end>. It can wait for the line. */
bool broker_session_publish(const char *end, const char *text);

/* Says goodbye if it can. It can wait 20 s for a login that runs. */
void broker_session_close(void);

#ifdef __cplusplus
}
#endif
