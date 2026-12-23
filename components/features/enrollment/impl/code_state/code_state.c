#include "code_state.h"

#define OPEN_US 15000000
#define SECOND 1000000LL
#define WAIT_FIRST_S 5
#define WAIT_MAX_S 60
#define RETRY_MAX_S 3600

static int within(int v, int min, int max) { return v < min ? min : v > max ? max : v; }

void code_state_begin(code_state_t *s) { *s = (code_state_t){.wait_s = WAIT_FIRST_S}; }

void code_state_open(code_state_t *s, int64_t now_us)
{
    if (s->phase == CODE_STATE_FAILED && s->shown) code_state_begin(s);
    s->shown = s->phase == CODE_STATE_FAILED;
    s->open_until_us = now_us + OPEN_US;
}

code_state_action_t code_state_next(code_state_t *s, bool needed, bool ready, int64_t now_us)
{
    if (!needed) {
        const int64_t open_until_us = s->open_until_us;
        code_state_begin(s);
        s->open_until_us = open_until_us;
        return CODE_STATE_REST;
    }
    if (!ready || now_us < s->next_us) return CODE_STATE_REST;
    if (s->phase == CODE_STATE_WAITING) return CODE_STATE_COLLECT;
    return s->phase == CODE_STATE_IDLE && now_us < s->open_until_us ? CODE_STATE_ASK : CODE_STATE_REST;
}

static void answered(code_state_t *s)
{
    s->trouble = false;
    s->wait_s = WAIT_FIRST_S;
}

void code_state_take_code(code_state_t *s, int expires_in_s, int interval_s, int64_t now_us)
{
    answered(s);
    s->phase = CODE_STATE_WAITING;
    s->interval_s = within(interval_s, 1, WAIT_MAX_S);
    s->ends_us = now_us + expires_in_s * SECOND;
    s->next_us = now_us + s->interval_s * SECOND;
}

void code_state_take_answer(code_state_t *s, code_state_action_t action, int status, int retry_after_s, int64_t now_us)
{
    const bool collect = action == CODE_STATE_COLLECT;
    if (collect && status == 202) {
        answered(s);
        s->next_us = now_us + s->interval_s * SECOND;
    } else if (collect && status == 404) { /* the code ended */
        answered(s);
        s->phase = CODE_STATE_IDLE;
        s->next_us = now_us;
    } else if (status == 400) {
        code_state_fail(s, "The server refused the request");
    } else if (status == 429 && retry_after_s > 0) {
        answered(s);
        s->next_us = now_us + within(retry_after_s, 1, RETRY_MAX_S) * SECOND;
    } else {
        s->trouble = true;
        s->next_us = now_us + s->wait_s * SECOND;
        s->wait_s = within(s->wait_s * 2, WAIT_FIRST_S, WAIT_MAX_S);
    }
}

void code_state_fail(code_state_t *s, const char *why)
{
    s->phase = CODE_STATE_FAILED;
    s->shown = false;
    s->why = why;
}

int code_state_minutes(const code_state_t *s, int64_t now_us)
{
    return s->ends_us <= now_us ? 0 : (int)((s->ends_us - now_us + 60 * SECOND - 1) / (60 * SECOND));
}
