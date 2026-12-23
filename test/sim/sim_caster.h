#pragma once
/* An NTRIP server behind the internet connection of the mower. Each second it sends some corrections, with useless bytes between them. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SIM_CASTER_SOCKET 1000

typedef enum {
    SIM_CASTER_STREAMS,       /* with the right login */
    SIM_CASTER_QUIET,         /* it takes the login and sends no corrections */
    SIM_CASTER_NO_ANSWER,     /* it opens the connection and says nothing */
    SIM_CASTER_CLOSES,        /* it opens the connection and closes it */
    SIM_CASTER_GONE,          /* no connection opens */
    SIM_CASTER_NO_MOUNTPOINT,
    SIM_CASTER_BUSY,          /* 503 */
} sim_caster_does_t;

extern sim_caster_does_t sim_caster;
extern const char *sim_caster_login; /* in Base64 */
extern int sim_caster_tries;
extern double sim_caster_try_s[100]; /* when each try began */
extern bool sim_caster_open;
extern int sim_caster_places; /* GGA sentences on the open connection */
extern char sim_caster_heard[4096]; /* the texts of the open connection */
extern unsigned sim_caster_sent, sim_caster_received; /* bytes, as the mower counts them */
extern int sim_caster_corrections; /* whole ones that the mower took */
extern uint32_t sim_caster_sum;

int sim_caster_select(double limit_s);
