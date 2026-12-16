#pragma once
/* A mower on the desk: motors, encoders, hub, PWM board, battery, button, console and flash, in simulated time.
 * The wiring is the table on wiki Mower-Hardware. */
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    double speed, turns;   /* shaft, positive forward (blade: clockwise) */
    double full, deadband; /* turns per second at 100 %, % */
    bool blocked;
} sim_shaft_t;

extern sim_shaft_t sim_shaft[3];
extern double sim_battery_volts; /* without load */
extern bool sim_bus_broken, sim_pwm_lost_power, sim_button;
extern bool sim_sda_stuck;       /* nine clock pulses free it */
extern int sim_disturbed_writes; /* the next writes to the PWM board that fail */
extern int sim_bus_speed;
extern int sim_saves_while_moving;
extern char sim_wifi_name[33], sim_wifi_password[65]; /* of the open network */
extern bool sim_wifi_broken;

void sim_boot(void); /* runs app_main */
void sim_run(double seconds);
void sim_type(const char *line);
const char *sim_output(void); /* since the last sim_clear */
void sim_clear(void);
double sim_power(int shaft); /* duty that reaches the motor, % */
