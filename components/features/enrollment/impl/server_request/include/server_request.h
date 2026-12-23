#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Sends JSON to an address of the server over HTTPS and waits for the answer, at most 15 s for each part of it.
 * Returns the status, or 0 without a whole answer. body gets the text of the answer. retry_after_s gets 0 if the server does not tell it. */
int server_request_post(const char *path, const char *json, char *body, size_t body_size, int *retry_after_s);

/* The address of the server, without a / at the end. */
const char *server_request_address(void);

#ifdef __cplusplus
}
#endif
