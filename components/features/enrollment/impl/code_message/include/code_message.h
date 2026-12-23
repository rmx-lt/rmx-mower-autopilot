#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The JSON of the requests to the server. */

#define CODE_MESSAGE_LINK_SIZE 129

typedef struct {
    char device_code[44]; /* secret: never on the page, in a log or in an error */
    char user_code[10];
    char link[CODE_MESSAGE_LINK_SIZE]; /* to the app, only characters that HTML can hold as they are */
    int expires_in_s, interval_s;
} code_message_code_t;

/* link holds a private key. */
typedef struct {
    char *name, *login, *link;
} code_message_certificates_t;

/* The caller frees the texts. NULL without memory. */
char *code_message_write_ask(const char *request);

char *code_message_write_collect(const char *device_code);

/* server: the address that link must have. False if the answer is not usable. */
bool code_message_read_code(const char *json, const char *server, code_message_code_t *out);

/* Call code_message_free also after false. */
bool code_message_read_certificates(const char *json, code_message_certificates_t *out);

void code_message_free(code_message_certificates_t *certificates);

#ifdef __cplusplus
}
#endif
