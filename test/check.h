#pragma once
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define CHECK_NEAR(a, b, e) do { const double a_ = (a), b_ = (b); if (!(a_ - b_ <= (e) && b_ - a_ <= (e))) { \
    fprintf(stderr, "%s:%d: %s is %g, expected %g\n", __FILE__, __LINE__, #a, a_, b_); exit(1); } } while (0)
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
