#include "firmware_signature.h"
#include <stdio.h>
#include <string.h>
#include "psa/crypto.h"

#ifndef PSA_WANT_ALG_RSA_PSS
#error "The check of the signature needs CONFIG_MBEDTLS_PKCS1_V21"
#endif

/* Offsets in the sector, from
 * https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/security/secure-boot-v2.html#signature-block-format */
#define SECTOR 4096
#define HASH 4
#define KEY 36 /* with its exponent and two helper numbers */
#define EXPONENT 420
#define SIGNATURE 812
#define NUMBER 384 /* bytes of the key and of the signature. They are little-endian */

static void turn(uint8_t *out, const uint8_t *number)
{
    for (int i = 0; i < NUMBER; i++) out[i] = number[NUMBER - 1 - i];
}

static bool is_our_key(const uint8_t *sector, const char *key)
{
    uint8_t print[32];
    char text[65];
    size_t n;
    if (psa_hash_compute(PSA_ALG_SHA_256, sector + KEY, SIGNATURE - KEY, print, sizeof print, &n) != PSA_SUCCESS) return false;
    for (int i = 0; i < 32; i++) sprintf(text + 2 * i, "%02x", print[i]);
    return strcmp(text, key) == 0;
}

bool firmware_signature_is_good(const uint8_t *sector, size_t size, const uint8_t hash[32], const char *key)
{
    static const uint8_t exponent[] = {1, 0, 1, 0};
    if (size != SECTOR || sector[0] != 0xE7 || sector[1] != 2 || memcmp(sector + HASH, hash, 32) != 0) return false;
    if (!is_our_key(sector, key) || memcmp(sector + EXPONENT, exponent, sizeof exponent) != 0) return false;

    /* The key as DER: a sequence of the two numbers. The first one has its top bit set, so it needs a zero in front. */
    uint8_t der[9 + NUMBER + 5] = {0x30, 0x82, 0x01, 0x8A, 0x02, 0x82, 0x01, 0x81, 0x00}, signature[NUMBER];
    static const uint8_t end[] = {0x02, 0x03, 0x01, 0x00, 0x01};
    turn(der + 9, sector + KEY);
    memcpy(der + 9 + NUMBER, end, sizeof end);
    turn(signature, sector + SIGNATURE);

    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_key_id_t id;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_RSA_PUBLIC_KEY);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_VERIFY_HASH);
    psa_set_key_algorithm(&attributes, PSA_ALG_RSA_PSS(PSA_ALG_SHA_256));
    if (psa_import_key(&attributes, der, sizeof der, &id) != PSA_SUCCESS) return false;
    const bool good = psa_verify_hash(id, PSA_ALG_RSA_PSS(PSA_ALG_SHA_256), hash, 32, signature, sizeof signature) == PSA_SUCCESS;
    psa_destroy_key(id);
    return good;
}
