#pragma once

/* A new private key, ECDSA P-256, in PEM format. The caller frees it, and never prints it. NULL if it fails. */
char *certificate_request_make_key(void);

/* The request for a certificate of this key, in PEM format. The caller frees it. NULL if it fails. */
char *certificate_request_write(const char *key);

#ifdef __cplusplus
extern "C" {
#endif


#ifdef __cplusplus
}
#endif
