#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define CHECK_NEAR(a, b, e) do { const double a_ = (a), b_ = (b); if (!(a_ - b_ <= (e) && b_ - a_ <= (e))) { \
    fprintf(stderr, "%s:%d: %s is %g, expected %g\n", __FILE__, __LINE__, #a, a_, b_); exit(1); } } while (0)
/* A file of make_firmware.py */
static inline size_t read_firmware(const char *name, uint8_t *out, size_t size)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.bin", FIRMWARE, name);
    FILE *file = fopen(path, "rb");
    CHECK(file);
    const size_t length = fread(out, 1, size, file);
    CHECK(length > 0 && length < size);
    fclose(file);
    return length;
}
#define SIM_PART_MAX (64 + 4096)
#include "psa/crypto.h"
/* The message of fw/chunk: wiki Mower-Protocol, Chunk transfer. Returns its size. */
static inline size_t write_part(uint8_t *m, const uint8_t *file, size_t size, const char *id, unsigned part)
{
    const size_t from = part * 4096, length = size - from < 4096 ? size - from : 4096;
    const uint32_t number[] = {part, (size + 4095) / 4096, size, length};
    uint8_t hash[32];
    size_t n;
    memcpy(m, "RMFW\1\1\100\0", 8);
    for (int i = 0; i < 16; i++) m[8 + i] = number[i / 4] >> 8 * (i % 4);
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)id, strlen(id), hash, sizeof hash, &n) == PSA_SUCCESS);
    memcpy(m + 24, hash, 8);
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, file, size, m + 32, 32, &n) == PSA_SUCCESS);
    memcpy(m + 64, file + from, length);
    return 64 + length;
}
/* A file of make_certificates.py. The caller frees it. */
static inline char *read_certificate(const char *name)
{
    char path[512];
    snprintf(path, sizeof path, "%s/%s.pem", CERTIFICATES, name);
    FILE *file = fopen(path, "rb");
    CHECK(file);
    char *text = calloc(1, 16384);
    CHECK(fread(text, 1, 16383, file) > 0);
    fclose(file);
    return text;
}
