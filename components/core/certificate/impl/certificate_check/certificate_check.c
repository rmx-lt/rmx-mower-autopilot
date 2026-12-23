#include <stdbool.h>
#include <string.h>
#include "certificate_check.h"
#include "mbedtls/oid.h"
#include "mbedtls/pk.h"
#include "mbedtls/x509_crt.h"

#define LABEL "abcdefghijklmnopqrstuvwxyz0123456789-"

static bool fits(const char *name, size_t length, const char *wanted)
{
    if (wanted) return strlen(wanted) == length && memcmp(name, wanted, length) == 0;
    const size_t mower = strspn(name, LABEL);
    return mower > 0 && mower < 64 && mower + strlen(CERTIFICATE_CHECK_DOMAIN) == length && strcmp(name + mower, CERTIFICATE_CHECK_DOMAIN) == 0;
}

static bool find_name(const mbedtls_x509_crt *certificate, const char *wanted, certificate_check_t *out)
{
    for (const mbedtls_x509_sequence *entry = &certificate->subject_alt_names; entry && entry->buf.p; entry = entry->next) {
        mbedtls_x509_subject_alternative_name san;
        if (mbedtls_x509_parse_subject_alt_name(&entry->buf, &san) != 0) continue;
        bool found = false;
        if (san.type == MBEDTLS_X509_SAN_DNS_NAME && san.san.unstructured_name.len < sizeof out->name) {
            memset(out->name, 0, sizeof out->name);
            memcpy(out->name, san.san.unstructured_name.p, san.san.unstructured_name.len);
            found = fits(out->name, san.san.unstructured_name.len, wanted);
        }
        mbedtls_x509_free_subject_alt_name(&san);
        if (found) return true;
    }
    return false;
}

static uint32_t unix_time(const mbedtls_x509_time *t)
{
    /* Days since 1970, with the year that starts in March, so that the leap day is its last day. */
    const int64_t year = t->mon > 2 ? t->year : t->year - 1, month = t->mon > 2 ? t->mon - 3 : t->mon + 9;
    const int64_t days = year * 365 + year / 4 - year / 100 + year / 400 + (153 * month + 2) / 5 + t->day - 1 - 719468;
    const int64_t seconds = days * 86400 + t->hour * 3600 + t->min * 60 + t->sec;
    return seconds < 1 ? 1 : seconds > UINT32_MAX ? UINT32_MAX : (uint32_t)seconds;
}

static bool find_login(const mbedtls_x509_crt *certificate, const char *wanted, certificate_check_t *out)
{
    const mbedtls_x509_name *subject = &certificate->subject;
    if (MBEDTLS_OID_CMP(MBEDTLS_OID_AT_CN, &subject->oid) != 0 || subject->next || subject->val.len >= sizeof out->name) return false;
    memset(out->name, 0, sizeof out->name);
    memcpy(out->name, subject->val.p, subject->val.len);
    const size_t length = strspn(out->name, LABEL);
    if (length != subject->val.len || length < 1 || length > 32 || out->name[0] == '-' || out->name[length - 1] == '-') return false;
    return !wanted || strcmp(out->name, wanted) == 0;
}

static const char *read(const char *text, const char *key_text, bool login, const char *wanted, certificate_check_t *out)
{
    const char *wrong = NULL;
    mbedtls_pk_context key;
    mbedtls_x509_crt certificate;
    mbedtls_pk_init(&key);
    mbedtls_x509_crt_init(&certificate);
    if (mbedtls_pk_parse_key(&key, (const unsigned char *)key_text, strlen(key_text) + 1, NULL, 0) != 0) wrong = "The private key is not readable";
    else if (mbedtls_x509_crt_parse(&certificate, (const unsigned char *)text, strlen(text) + 1) != 0) wrong = "A certificate is not readable";
    else if (mbedtls_pk_check_pair(&certificate.pk, &key) != 0) wrong = "The key does not fit the certificate";
    else if (login && !find_login(&certificate, wanted, out)) wrong = "The certificate is for another name";
    else if (!login && !find_name(&certificate, wanted, out)) wrong = wanted ? "The certificate is for another name" : "The certificate is not for a name under direct.rmx.lt";
    else out->until = unix_time(&certificate.valid_to);
    mbedtls_x509_crt_free(&certificate);
    mbedtls_pk_free(&key);
    return wrong;
}

const char *certificate_check_read(const char *text, const char *wanted, certificate_check_t *out) { return read(text, text, false, wanted, out); }

const char *certificate_check_read_login(const char *text, const char *key, const char *name, certificate_check_t *out)
{
    return read(text, key, true, name, out);
}
