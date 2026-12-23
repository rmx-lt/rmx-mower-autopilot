#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CRASH_MESSAGE_HEADER 64
#define CRASH_MESSAGE_PART 4096 /* bytes of the report in one message. Only the last one has less */

typedef struct {
    uint32_t boot, size;
    const char *sha256, *elf_sha256, *task, *reason; /* the last two are empty when they are not known */
} crash_message_info_t;

typedef struct {
    char id[65];     /* empty: it was missing or wrong */
    char sha256[65]; /* of the report */
    uint32_t chunk;
} crash_message_request_t;

/* The texts are from malloc. NULL: no memory */
char *crash_message_write_info(const crash_message_info_t *info);
char *crash_message_write_error(const char *id, const char *code, const char *message);

/* False: not a request. The id is there if it can be read. */
bool crash_message_read_request(const char *json, crash_message_request_t *out);

/* The server has the report with this SHA-256. */
bool crash_message_read_done(const char *json, char sha256[65]);

uint32_t crash_message_count_parts(uint32_t size);

/* The request must fit the report. Returns how many bytes of the report follow the header, or 0 when the header failed. */
size_t crash_message_write_header(uint8_t out[CRASH_MESSAGE_HEADER], const crash_message_request_t *request, uint32_t size);

#ifdef __cplusplus
}
#endif
