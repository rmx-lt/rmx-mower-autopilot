#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* sector: the last 4096 bytes of the file. hash: the SHA-256 of everything before them.
 * key: the fingerprint of our key in hex, as "espsecure digest-sbv2-public-key" makes it. An empty one fits nothing. */
bool firmware_signature_is_good(const uint8_t *sector, size_t size, const uint8_t hash[32], const char *key);

#ifdef __cplusplus
}
#endif
