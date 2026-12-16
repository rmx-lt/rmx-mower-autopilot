/* The firmware on a simulated mower in real time, for test_link_script.py. Lines on stdin:
 * OPEN, LEAVE, SEND <message>, BLOCK <shaft>. Each message of the mower is a line on stdout. CLOSED: the mower closed the link. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "direct_link.h"
#include "sim.h"

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

static void *read_lines(void *arg)
{
    static char line[8192];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        pthread_mutex_lock(&s_lock);
        if (strcmp(line, "OPEN") == 0) sim_link_open(NULL);
        else if (strcmp(line, "LEAVE") == 0) sim_link_leave();
        else if (strncmp(line, "SEND ", 5) == 0) sim_link_send(line + 5);
        else if (strncmp(line, "BLOCK ", 6) == 0) sim_shaft[atoi(line + 6)].blocked = true;
        pthread_mutex_unlock(&s_lock);
    }
    _Exit(0);
}

int main(void)
{
    sim_boot();
    sim_type("wifi a-test-password");
    sim_run(1);
    if (direct_link_init(1, 1) != ESP_OK) return 1;
    pthread_t reader;
    pthread_create(&reader, NULL, read_lines, NULL);
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    bool open = false;
    for (double done = 0;; nanosleep(&(struct timespec){.tv_nsec = 2000000}, NULL)) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        const double passed = now.tv_sec - start.tv_sec + (now.tv_nsec - start.tv_nsec) * 1e-9;
        pthread_mutex_lock(&s_lock);
        sim_run(passed - done);
        done = passed;
        fputs(sim_link_output(), stdout);
        sim_clear();
        if (open && !sim_link_is_open()) puts("CLOSED");
        open = sim_link_is_open();
        pthread_mutex_unlock(&s_lock);
        fflush(stdout);
    }
}
