#include "certificate_request.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "mbedtls/pk.h"
#include "mbedtls/x509_csr.h"
#include "psa/crypto.h"

#define KEY_SIZE 512
#define REQUEST_SIZE 1024

char *certificate_request_make_key(void)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    psa_set_key_type(&attributes, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attributes, 256);
    psa_set_key_usage_flags(&attributes, PSA_KEY_USAGE_EXPORT | PSA_KEY_USAGE_SIGN_HASH | PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attributes, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    psa_key_id_t id = 0;
    if (psa_crypto_init() != PSA_SUCCESS || psa_generate_key(&attributes, &id) != PSA_SUCCESS) return NULL;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    char *text = calloc(1, KEY_SIZE);
    const bool made = text && mbedtls_pk_copy_from_psa(id, &key) == 0 && mbedtls_pk_write_key_pem(&key, (unsigned char *)text, KEY_SIZE) == 0;
    mbedtls_pk_free(&key);
    psa_destroy_key(id);
    if (made) return text;
    free(text);
    return NULL;
}

char *certificate_request_write(const char *key_text)
{
    mbedtls_pk_context key;
    mbedtls_x509write_csr request;
    mbedtls_pk_init(&key);
    mbedtls_x509write_csr_init(&request);
    mbedtls_x509write_csr_set_md_alg(&request, MBEDTLS_MD_SHA256);
    mbedtls_x509write_csr_set_key(&request, &key);
    char *text = calloc(1, REQUEST_SIZE);
    /* The server ignores the name: a person chooses it. */
    const bool made = text && mbedtls_pk_parse_key(&key, (const unsigned char *)key_text, strlen(key_text) + 1, NULL, 0) == 0 &&
                      mbedtls_x509write_csr_set_subject_name(&request, "CN=mower") == 0 &&
                      mbedtls_x509write_csr_pem(&request, (unsigned char *)text, REQUEST_SIZE) == 0;
    mbedtls_x509write_csr_free(&request);
    mbedtls_pk_free(&key);
    if (made) return text;
    free(text);
    return NULL;
}
