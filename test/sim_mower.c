/* The firmware on a simulated mower in real time, for test_link_script.py. Lines on stdin:
 * OPEN, LEAVE, SEND <message>: the direct link. SECOND_OPEN, SECOND_LEAVE, SECOND_SEND <message>: a second connection, through the broker.
 * USB <line>, BLOCK <shaft>, KEEP <shaft>.
 * Lines on stdout: LINK <message>, SECOND <message>, USB <line>, and CLOSED when the mower closed the link. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "check.h"
#include "cJSON.h"
#include "direct_link.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "internet_clock.h"
#include "sim.h"
#include "sim_broker.h"
#include "sim_server.h"

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;

/* The second connection goes through the simulated broker. As the real server, it gives each setpoint its time. */
static bool s_second;
static char s_second_state[4097];

static void send_second(char *text)
{
    cJSON *message = cJSON_Parse(text), *data = cJSON_GetObjectItem(message, "data");
    CHECK(data);
    const bool drive = strcmp(cJSON_GetStringValue(cJSON_GetObjectItem(message, "type")), "drive") == 0;
    double now;
    CHECK(internet_clock_read(&now));
    if (drive) cJSON_AddNumberToObject(data, "time", now);
    char *json = cJSON_PrintUnformatted(data);
    if (drive) sim_broker_drive(json);
    else sim_broker_send(json, false);
    free(json);
    cJSON_Delete(message);
}

static void print_second(void)
{
    char answers[16384];
    strcpy(answers, sim_broker_answers_text());
    sim_broker_clear();
    if (!s_second) return;
    for (char *line = strtok(answers, "\n"); line; line = strtok(NULL, "\n")) printf("SECOND {\"type\":\"cmd/ack\",\"data\":%s}\n", line);
    if (strcmp(s_second_state, sim_broker_state()) == 0) return;
    strcpy(s_second_state, sim_broker_state());
    printf("SECOND {\"type\":\"state\",\"data\":%s}\n", s_second_state);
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
        else if (strcmp(line, "SECOND_OPEN") == 0) s_second = true, s_second_state[0] = 0;
        else if (strcmp(line, "SECOND_LEAVE") == 0) s_second = false;
        else if (strncmp(line, "SECOND_SEND ", 12) == 0) send_second(line + 12);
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
    sim_server_name = "mower-01"; /* a person opens the page and approves the code at once */
    for (int i = 0; i < 120 && !sim_broker_state()[0]; i++) {
        sim_page(HTTP_GET, "/");
        sim_run(1);
    }
    CHECK(sim_broker_state()[0]);
    sim_clear();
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
        print_second();
        sim_clear();
        if (open && !sim_link_is_open()) puts("CLOSED");
        open = sim_link_is_open();
        pthread_mutex_unlock(&s_lock);
        fflush(stdout);
    }
}
