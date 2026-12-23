#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    BROKER_SESSION_CONNECTED,
    BROKER_SESSION_SUBSCRIBED, /* the broker gives every message for the mower */
    BROKER_SESSION_SERVER_ONLINE,
    BROKER_SESSION_SERVER_OFFLINE,
    BROKER_SESSION_REFUSED, /* the broker ended the login after the mower accepted the certificate of the broker */
    BROKER_SESSION_ENDED,   /* every other end, also of a login */
} broker_session_event_t;

/* Comes from the task of the connection. After REFUSED or ENDED, only broker_session_close is useful. */
typedef void (*broker_session_note_t)(broker_session_event_t event);

/* A message on the topic mower/<name>/<end>, from the task of the connection. size is 0 if it was too long. */
typedef void (*broker_session_receive_t)(const char *end, const char *data, size_t size);

/* Starts one login and returns at once. The texts must stay until the first event. False: no memory. */
bool broker_session_open(const char *name, const char *certificate, const char *key, unsigned priority, uint32_t stack_size, broker_session_note_t note, broker_session_receive_t receive);

/* Sends text to the topic mower/<name>/<end>. keep: the broker keeps it for who comes later. It can wait for the line. */
bool broker_session_publish(const char *end, const char *text, bool keep);

/* The next two are for a message that must not get lost: the caller keeps it until the broker has it. */
typedef struct {
    unsigned session;
    int id;
    int64_t sent_us;
} broker_session_delivery_t;

bool broker_session_deliver(const char *end, const void *data, size_t size, broker_session_delivery_t *out);

/* LOST: send it again. The broker can have it all the same. */
typedef enum { BROKER_SESSION_WAITING, BROKER_SESSION_DELIVERED, BROKER_SESSION_LOST } broker_session_delivery_state_t;

broker_session_delivery_state_t broker_session_look(const broker_session_delivery_t *delivery);

/* The same as publish for a value that is old after a moment: when the line fails, it is lost. */
bool broker_session_tell(const char *end, const char *text);

/* False while a message waits for its confirmation. */
bool broker_session_is_idle(void);

/* The bytes of the MQTT packets with this topic since the start, over all sessions. The topic is without mower/<name>/, and it stays valid.
 * False: there are less topics. Any task can call it. */
bool broker_session_count(unsigned n, const char **topic, uint32_t *up, uint32_t *down);

/* Says goodbye if it can. It can wait 20 s for a login that runs. */
void broker_session_close(void);

#ifdef __cplusplus
}
#endif
