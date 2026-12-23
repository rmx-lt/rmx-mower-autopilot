/* The firmware on a simulated mower in real time, for test_link_script.py. Lines on stdin:
 * OPEN, LEAVE, SEND <message>: the direct link. SECOND_OPEN, SECOND_LEAVE, SECOND_SEND <message>: a second connection.
 * USB <line>, BLOCK <shaft>, KEEP <shaft>.
 * Lines on stdout: LINK <message>, SECOND <message>, USB <line>, and CLOSED when the mower closed the link. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "check.h"
#include "control_receive.h"
#include "direct_link.h"
#include "esp_timer.h"
#include "sim.h"

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

/* The second connection speaks with control directly, with the messages of the direct link. */
static void send_second(const char *type, const char *json) { printf("SECOND {\"type\":\"%s\",\"data\":%s}\n", type, json); }

static void receive_second(char *text)
{
    static const char start[] = "{\"type\": \"", middle[] = "\", \"data\": ";
    char *type = text + strlen(start), *data = strstr(text, middle);
    CHECK(strncmp(text, start, strlen(start)) == 0 && data);
    *data = 0;
    data += strlen(middle);
    data[strlen(data) - 1] = 0;
    control_receive_message(CONTROL_SERVER, type, data);
}

static void print_lines(const char *kind, const char *text)
{
    for (size_t size; *text; text += size + (text[size] == '\n')) {
        size = strcspn(text, "\n");
        if (size) printf("%s %.*s\n", kind, (int)size, text);
    }
}

static void *read_lines(void *arg)
{
    static char line[8192];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = 0;
        pthread_mutex_lock(&s_lock);
        if (strcmp(line, "OPEN") == 0) sim_link_open(NULL);
        else if (strcmp(line, "LEAVE") == 0) sim_link_leave();
        else if (strncmp(line, "SEND ", 5) == 0) sim_link_send(line + 5);
        else if (strcmp(line, "SECOND_OPEN") == 0) control_open(CONTROL_SERVER, send_second, NULL);
        else if (strcmp(line, "SECOND_LEAVE") == 0) control_close(CONTROL_SERVER);
        else if (strncmp(line, "SECOND_SEND ", 12) == 0) receive_second(line + 12);
        else if (strncmp(line, "USB ", 4) == 0) sim_type(line + 4);
        else if (strncmp(line, "BLOCK ", 6) == 0) sim_shaft[atoi(line + 6)].blocked = true;
        else if (strncmp(line, "KEEP ", 5) == 0) sim_shaft[atoi(line + 5)].keeps = true;
        pthread_mutex_unlock(&s_lock);
    }
    _Exit(0);
}

int main(void)
{
    char *pem = read_certificate("mower");
    sim_store_old_certificate(pem);
    free(pem);
    sim_boot();
    sim_type("wifi a-test-password");
    sim_run(1);
    sim_clear();
    if (direct_link_init(1, 1) != ESP_OK) return 1;
    pthread_t reader;
    pthread_create(&reader, NULL, read_lines, NULL);
    struct timespec start, now;
    clock_gettime(CLOCK_MONOTONIC, &start);
    const int64_t start_us = esp_timer_get_time();
    bool open = false;
    for (;; nanosleep(&(struct timespec){.tv_nsec = 2000000}, NULL)) {
        clock_gettime(CLOCK_MONOTONIC, &now);
        const double passed = now.tv_sec - start.tv_sec + (now.tv_nsec - start.tv_nsec) * 1e-9;
        pthread_mutex_lock(&s_lock);
        sim_run(passed - (esp_timer_get_time() - start_us) * 1e-6);
        print_lines("LINK", sim_link_output());
        print_lines("USB", sim_output());
        sim_clear();
        if (open && !sim_link_is_open()) puts("CLOSED");
        open = sim_link_is_open();
        pthread_mutex_unlock(&s_lock);
        fflush(stdout);
    }
}
