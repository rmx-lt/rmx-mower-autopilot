#pragma once
/* The server that gives the certificates: wiki Mower-Protocol, Certificates by one-time code. It stops the test after a request that breaks the contract. */
#include <stdbool.h>

extern const char *sim_server_name; /* the person approved the code for this name. NULL: not yet */
extern const char *sim_server_link; /* the file of make_certificates.py that it gives as the certificate of the link */
extern const char *sim_server_until; /* the end of the login certificate, as 20360101000000 */
extern bool sim_server_other_key;   /* the login certificate is for the key of somebody else */
extern int sim_server_status;       /* it answers with this status, 0: as the contract says */
extern int sim_server_retry_after;  /* s, with sim_server_status */
extern int sim_server_lost;         /* this many of the next answers get lost */
extern int sim_server_asks, sim_server_collects;

const char *sim_server_code(void);   /* the last one for a person */
const char *sim_server_secret(void); /* the last device code */
