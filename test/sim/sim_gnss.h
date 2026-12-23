#pragma once
/* The GNSS module: it sends nothing until it gets the command, and refuses a command after a stray byte. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

extern bool sim_gnss_connected;
extern bool sim_gnss_damaged;     /* one wrong character in each message */
extern const char *sim_gnss_kind; /* position type, NULL: no solution */
extern double sim_gnss_latitude, sim_gnss_longitude, sim_gnss_speed, sim_gnss_speed_deviation, sim_gnss_track, sim_gnss_correction_age;
extern int sim_gnss_refused; /* commands */
extern int sim_gnss_corrections, sim_gnss_broken_corrections;
extern uint32_t sim_gnss_sum; /* of the good ones */
/* The antenna is on a mower that its wheels move on the ground. The next three are the middle of the axle. */
extern bool sim_gnss_drives;
extern double sim_axle_latitude, sim_axle_longitude, sim_axle_heading; /* degrees */

void sim_gnss_restart(void); /* it forgets its commands */
void sim_gnss_start(void);   /* it also says that it started */
void sim_gnss_take(const char *data, size_t size);
size_t sim_gnss_give(char *out, size_t size, int64_t now_us);
