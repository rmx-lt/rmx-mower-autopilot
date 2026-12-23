#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Sends one message to the server, on mower/<name>/<type>. False: it did not go out. */
typedef bool (*crash_sender_send_t)(const char *type, const void *data, size_t size);

esp_err_t crash_sender_init(crash_sender_send_t send);

/* A message of the server on crash/req or crash/done. It comes from any task and returns at once. */
void crash_sender_take(const char *type, const char *json);

/* Again and again while the link to the server is up. link: its number, a new one for each start of the link. */
void crash_sender_run(unsigned link);

#ifdef __cplusplus
}
#endif
