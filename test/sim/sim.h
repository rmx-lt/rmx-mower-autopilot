#pragma once
/* A mower on the desk: motors, encoders, hub, PWM board, battery, button, console and flash, in simulated time.
 * The wiring is the table on wiki Mower-Hardware. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    double speed, turns;   /* shaft, positive forward (blade: clockwise) */
    double full, deadband; /* turns per second at 100 %, % */
    double load;           /* turns per second that it loses */
    double inertia;        /* 1: as a wheel */
    bool blocked, keeps;   /* keeps: it goes on without power */
} sim_shaft_t;

extern sim_shaft_t sim_shaft[3];
extern double sim_battery_volts; /* without load */
extern bool sim_bus_broken, sim_pwm_lost_power, sim_button;
extern bool sim_sda_stuck;       /* nine clock pulses free it */
extern int sim_disturbed_writes; /* the next writes to the PWM board that fail at their end */
extern int sim_refused_writes;   /* the next writes to the PWM board that fail at its address */
extern int sim_late_messages;    /* the next messages that end only at their time limit, with SDA and SCL high */
extern bool sim_hub_lost_power;  /* the message at this moment fails too */
extern bool sim_no_contact[3];   /* encoders */
extern double sim_hang_s;        /* the program hangs so long in the next message */
extern int sim_clocks_while_on;  /* clock pulses while the outputs were on: they can change the PWM board */
extern int sim_failed_reads;     /* the next encoder readings that fail */
extern int64_t sim_read_us[3][3]; /* when each encoder was read, the last time at the end */
extern int sim_driver_us;        /* estimate: what ESP-IDF needs around one transfer */
extern int sim_bus_speed;
extern int sim_saves_while_moving;
extern char sim_wifi_name[33], sim_wifi_password[65]; /* of the open network */
extern bool sim_wifi_broken;
void sim_wifi_client(bool joins);
extern bool sim_wifi_silent; /* the Wi-Fi chip answers no question */
extern int sim_reset_reason; /* of ESP-IDF */
extern int sim_measurements; /* how often the firmware stopped the cores to read the tasks */

extern int sim_mutex_errors;
extern uint32_t sim_free_memory; /* without connections */
/* With sim_memory_counts, each connection takes its part: 35 KB for a phone, 68 KB for a login at the broker, 45 KB after it, and 20 KB until its end. */
extern bool sim_memory_counts;
extern uint32_t sim_lowest_memory;
void sim_use_memory(int bytes);
typedef enum { SIM_MEMORY_GOOD, SIM_NO_TLS, SIM_NO_TLS_SESSION, SIM_NO_HANDSHAKE, SIM_NO_CLIENT, SIM_NO_CLIENT_TASK, SIM_NO_LOGIN } sim_no_memory_t;
extern sim_no_memory_t sim_no_memory; /* what gets no memory */
extern bool sim_flash_full;
extern void (*sim_crash)(const char *details);
/* The report of a crash in the flash. reason NULL: only the cause. Its last byte is the checksum of the simulator: change one byte, and it is damaged. */
extern uint8_t sim_report[1 << 18];
void sim_report_write(size_t size, const char *reason);
extern void (*sim_restart)(void); /* must not return. NULL: a restart is an error */
void sim_store_old_certificate(const char *text); /* before sim_boot: what firmware without the partition of the identity stored */
bool sim_has_old_certificate(void);
void sim_flash_file(const char *path, bool save); /* the keys and the certificates, for a restart in another process */
void sim_memory_file(const char *path, bool save); /* the number of the start, and the memory that a restart does not clear */
extern void (*sim_time_asked)(void); /* comes in the middle of whatever asks for the time, as another task would */
int sim_running(const char *task); /* how many tasks with this name exist */
extern int64_t sim_clock_shift_s; /* of the time server against the computer */
extern bool sim_router_offered;
extern char sim_names_network[6], sim_link_network[6], sim_page_network[6]; /* the networks that the servers are open to */

/* Sends a DNS message to the mower and returns the size of the answer in the same buffer of 512 bytes, 0 without an answer. */
size_t sim_ask_name(uint8_t *message, size_t size);

/* A client of the direct link. It answers pings while sim_client_alive is set. */
extern bool sim_client_alive;
extern bool sim_send_blocks; /* each send waits 1 s and fails, as with full buffers */
extern int sim_kept_connections; /* closed while the client was gone, and TCP still keeps the texts for it */
extern double sim_handshake_s;   /* how long the client takes to open an encrypted connection */
bool sim_link_open(const char *origin); /* NULL: not a browser. False if refused */
const char *sim_link_certificate(void); /* what the last connection used */
void sim_link_send(const char *text);
void sim_link_leave(void);
bool sim_link_is_open(void);
const char *sim_link_output(void); /* messages since the last sim_clear, one per line. CLOSE <code> <reason>: a close to the older client */

/* A person asks for a page of port 80. Returns the status. */
int sim_page(int method, const char *path);
const char *sim_page_text(void);

void sim_boot(void); /* runs app_main */
extern bool sim_no_buffers; /* before sim_boot: no memory for the buffers that the parts take at the start */
void sim_run(double seconds);
void sim_type(const char *line);
const char *sim_output(void); /* since the last sim_clear */
void sim_clear(void);
double sim_power(int shaft); /* duty that reaches the motor, % */
