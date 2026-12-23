#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CODE_PAGE_NO_INTERNET, /* also without a clock or an answer from the server */
    CODE_PAGE_WAITING,
    CODE_PAGE_DONE,
    CODE_PAGE_FAILED
} code_page_kind_t;

typedef struct {
    code_page_kind_t kind;
    bool refused;           /* the broker refused the login certificate */
    bool online;
    const char *reason;     /* without internet: what the mower waits for. Failed: what failed */
    const char *code, *link;
    int minutes;            /* the code is still valid */
    const char *name;       /* of the mower */
} code_page_t;

/* The page in HTML. No text in it is escaped. The caller frees it. NULL without memory. */
char *code_page_write(const code_page_t *page);

#ifdef __cplusplus
}
#endif
