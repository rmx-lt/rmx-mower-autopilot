#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* When the mower asks the server. The rules are the ones of wiki Mower-Protocol, Certificates by one-time code. Start with code_state_begin. */

typedef enum { CODE_STATE_REST, CODE_STATE_ASK, CODE_STATE_COLLECT } code_state_action_t;

typedef struct {
    enum { CODE_STATE_IDLE, CODE_STATE_WAITING, CODE_STATE_FAILED } phase;
    bool trouble;         /* the last request got no usable answer */
    bool shown;           /* a person saw the failure */
    const char *why;      /* of the failure */
    int64_t open_until_us; /* the page */
    int64_t next_us, ends_us;
    int interval_s, wait_s;
} code_state_t;

void code_state_begin(code_state_t *s);

/* A person loads the page. After a failure that was shown, this starts a new try. */
void code_state_open(code_state_t *s, int64_t now_us);

/* ready: the internet and the clock are there. */
code_state_action_t code_state_next(code_state_t *s, bool needed, bool ready, int64_t now_us);

void code_state_take_code(code_state_t *s, int expires_in_s, int interval_s, int64_t now_us);

/* The answer to action that brought no code and no certificates. status 0: no answer. retry_after_s 0: not told. */
void code_state_take_answer(code_state_t *s, code_state_action_t action, int status, int retry_after_s, int64_t now_us);

void code_state_fail(code_state_t *s, const char *why);

int code_state_minutes(const code_state_t *s, int64_t now_us);

#ifdef __cplusplus
}
#endif
