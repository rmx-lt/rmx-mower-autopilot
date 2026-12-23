#pragma once
/* The gateway board with its modem, on the other end of UART1: wiki Mower-Protocol, Bridge link. */
#include <stdbool.h>
#include <stddef.h>

extern bool sim_gateway_connected;
extern const char *sim_gateway_version; /* NULL: a firmware from before the question */
extern bool sim_modem_on;
extern int sim_radio_steps;       /* times that the modem joined or left the network */
extern bool sim_radio_on;         /* false: no mobile network */
extern int sim_gateway_questions; /* for the version */
extern int sim_gateway_pauses;
extern int sim_gateway_lost;      /* modem bytes that did not fit after a pause */
extern int sim_gateway_damaged;   /* frames from the mower that were not valid */
extern int sim_gateway_damage;    /* this many of the next frames to the mower get a wrong bit */
extern bool sim_modem_wrong;      /* the modem gives a file back with one wrong byte */

extern bool sim_internet;         /* false: the open connection ends, and a new one fails */
extern bool sim_internet_dead;    /* the open connection carries no data. A new one does */
extern int sim_sessions;
extern int sim_dials;
extern int sim_signal;            /* dBm */

void sim_gateway_restart(void);

/* For sim.c */
void sim_gateway_step(void); /* each ms */
void sim_gateway_take(const void *data, size_t size);
bool sim_gateway_waiting(void);  /* bytes for the mower */
size_t sim_gateway_give(void *out, size_t size);
