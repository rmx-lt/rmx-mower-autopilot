#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "psa/crypto.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FIRMWARE_FILE_PART 4096
#define FIRMWARE_FILE_MESSAGE (64 + FIRMWARE_FILE_PART)

/* One part from the server. data points into the message. */
typedef struct {
    uint32_t number, count, size;
    const uint8_t *hash; /* SHA-256 of the whole file */
    const uint8_t *data;
    size_t length;
} firmware_file_part_t;

/* A file that comes in parts. Start with all zero. */
typedef struct {
    uint32_t next, count, size;
    uint8_t hash[32];
    uint8_t signed_hash[32]; /* SHA-256 of everything before the last part, when the file is whole */
    psa_hash_operation_t sum;
} firmware_file_t;

void firmware_file_write_request(char *out, size_t size, const char *id, const char *file, uint32_t number);

/* False if it is not the answer to the request with this id. */
bool firmware_file_read_part(const uint8_t *message, size_t size, const char *id, firmware_file_part_t *out);

/* True if the server refused the request with this id. The error "internal" is no refusal: a server that shuts down sends it. */
bool firmware_file_read_error(const char *json, const char *id);

/* True if the first part starts a firmware of this project with this version. */
bool firmware_file_is_version(const firmware_file_part_t *first, const char *project, const char *version);

/* False if it is not the next part of the same file. */
bool firmware_file_add(firmware_file_t *file, const firmware_file_part_t *part);

bool firmware_file_is_whole(const firmware_file_t *file);

/* True if the hash is right. Ends the sum also for a file that is not whole. */
bool firmware_file_finish(firmware_file_t *file);

#ifdef __cplusplus
}
#endif
