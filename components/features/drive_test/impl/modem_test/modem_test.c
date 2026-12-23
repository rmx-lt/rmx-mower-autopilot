#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "gateway_link_data.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "internet_pause.h"
#include "modem_test.h"

/* wiki Mower-Gateway-SIM7600. The modem takes the bytes of a file at full speed, but loses AT lines without a gap. */
#define FILE_SIZE 12400
#define FILE_NAME "bridge_test.bin"
#define ROUNDS 8
#define PRESS_MS 500
#define GAP_US 100000
#define SECOND 1000000
#define BYTES_PER_CALL 1000 /* 11 ms on the link, so that the caller is not late */

typedef enum { PAUSE, POWER, SWITCH_ON, HELLO, QUIET, ECHO_OFF, OPEN, SEND, READ, FOLDER, DELETE, ECHO_ON, END } step_t;

static const struct { const char *name; int seconds; } s_step_info[] = {
    [PAUSE] = {"the internet connection gives the modem free", 200},
    [POWER] = {"the gateway board tells the state of the modem", 4},
    [SWITCH_ON] = {"the modem switches on", 40},
    [HELLO] = {"the modem answers AT", 40},
    [QUIET] = {"the start messages of the modem end", 60},
    [ECHO_OFF] = {"echo off", 3},
    [OPEN] = {"the modem opens a file", 5},
    [SEND] = {"the modem takes the file", 15},
    [READ] = {"the file comes back", 15},
    [FOLDER] = {"folder", 3},
    [DELETE] = {"delete the file", 5},
    [ECHO_ON] = {"echo on", 3},
};

static step_t s_step;
static int64_t s_began_us, s_command_us, s_heard_us;
static bool s_asked, s_ok, s_error, s_prompt, s_end;
static char s_line[48];
static size_t s_line_size, s_block; /* s_block: bytes of the file that follow the line */
static int s_round;
static size_t s_sent, s_back, s_wrong;

static uint8_t pattern(size_t i) { return ((uint32_t)(s_round * FILE_SIZE + i) * 2654435761u) >> 24; }

static void go(step_t step)
{
    s_step = step;
    s_began_us = esp_timer_get_time();
    s_asked = false;
}

static void finish(bool pass)
{
    modem_test_stop();
    printf("RESULT modem: %s, %u bytes sent, %u came back, %u wrong\n", pass ? "PASS" : "FAIL", (unsigned)s_sent, (unsigned)s_back,
           (unsigned)s_wrong);
}

/* A text of the modem is never printed: it can hold its identity. */
static void read_line(void)
{
    s_line[s_line_size] = 0;
    s_line_size = 0;
    if (strcmp(s_line, "OK") == 0) s_ok = true;
    else if (strstr(s_line, "ERROR")) s_error = true;
    else if (strncmp(s_line, "+CFTRANTX: DATA,", 16) == 0) s_block = strtoul(s_line + 16, NULL, 10);
    else if (strcmp(s_line, "+CFTRANTX: 0") == 0) s_end = true;
}

static void hear(int64_t now)
{
    static uint8_t data[512];
    size_t size;
    while ((size = gateway_link_data_read(data, sizeof data, 0)) > 0) {
        s_heard_us = now;
        for (size_t i = 0; i < size; i++) {
            const char c = data[i];
            if (s_block) {
                const size_t at = s_back - (size_t)s_round * FILE_SIZE;
                s_wrong += at >= FILE_SIZE || data[i] != pattern(at);
                s_back++;
                s_block--;
            } else if (c == '\n') {
                read_line();
            } else if (c == '>' && s_line_size == 0) {
                s_prompt = true;
            } else if (c != '\r' && s_line_size < sizeof s_line - 1) {
                s_line[s_line_size++] = c;
            }
        }
    }
}

/* Sends the command once, after a gap, and again every second when it repeats. */
static void command(const char *text, bool repeats, int64_t now)
{
    if (s_asked ? !repeats || now - s_command_us < SECOND : now - s_began_us < GAP_US) return;
    s_ok = s_error = s_prompt = s_end = false;
    s_asked = true;
    s_command_us = now;
    gateway_link_data_write(text, strlen(text), 0);
}

static void send_file(void)
{
    uint8_t data[BYTES_PER_CALL];
    const size_t done = s_sent - (size_t)s_round * FILE_SIZE;
    const size_t size = FILE_SIZE - done < sizeof data ? FILE_SIZE - done : sizeof data;
    for (size_t i = 0; i < size; i++) data[i] = pattern(done + i);
    s_sent += gateway_link_data_write(data, size, 0);
}

static void end_round(void)
{
    printf("modem: %u bytes sent, %u came back, %u wrong\n", (unsigned)s_sent, (unsigned)s_back, (unsigned)s_wrong);
    if (s_wrong || s_back != s_sent) {
        finish(false);
        return;
    }
    s_round++;
    go(s_round == ROUNDS ? FOLDER : OPEN);
}

esp_err_t modem_test_init(void)
{
    esp_err_t err = gateway_link_data_init();
    if (err == ESP_OK) err = gateway_link_power_init();
    if (err == ESP_OK) err = gateway_link_power_key_init();
    if (err == ESP_OK) err = internet_pause_init();
    return err;
}

void modem_test_start(void)
{
    s_round = 0;
    s_sent = s_back = s_wrong = s_block = s_line_size = 0;
    internet_pause_begin();
    printf("modem: the internet connection ends. During a start of the modem this takes up to 3 minutes\n");
    go(PAUSE);
}

void modem_test_stop(void)
{
    gateway_link_data_stop();
    internet_pause_end();
    s_step = END;
}

bool modem_test_continue(void)
{
    const int64_t now = esp_timer_get_time();
    if (s_step != PAUSE) hear(now);
    switch (s_step) {
    case PAUSE:
        if (!internet_pause_ready()) break;
        gateway_link_data_start();
        go(POWER);
        break;
    case POWER:
        if (gateway_link_power_read() == GATEWAY_LINK_POWER_ON) go(HELLO);
        if (gateway_link_power_read() == GATEWAY_LINK_POWER_OFF) {
            printf("modem: it is off and gets switched on\n");
            gateway_link_power_key_press(PRESS_MS);
            go(SWITCH_ON);
        }
        break;
    case SWITCH_ON:
        if (gateway_link_power_read() == GATEWAY_LINK_POWER_ON) go(HELLO);
        break;
    case HELLO:
        command("AT\r", true, now);
        if (!s_asked || !s_ok) break;
        printf("modem: AT is answered with OK\n");
        go(QUIET);
        break;
    case QUIET: /* a modem that just started still talks for some seconds */
        if (now - s_heard_us >= 3 * SECOND) go(ECHO_OFF);
        break;
    case ECHO_OFF:
        command("ATE0\r", false, now);
        if (s_asked && s_ok) go(OPEN);
        break;
    case OPEN:
        command("AT+CFTRANRX=\"c:/" FILE_NAME "\",12400\r", false, now);
        if (s_asked && s_prompt) {
            s_ok = false;
            go(SEND);
        }
        break;
    case SEND:
        if (s_sent < (size_t)(s_round + 1) * FILE_SIZE) send_file();
        else if (s_ok) go(READ);
        break;
    case READ:
        command("AT+CFTRANTX=\"c:/" FILE_NAME "\"\r", false, now);
        if (s_asked && s_end) end_round();
        break;
    case FOLDER:
        command("AT+FSCD=C:\r", false, now);
        if (s_asked && s_ok) go(DELETE);
        break;
    case DELETE:
        command("AT+FSDEL=" FILE_NAME "\r", false, now);
        if (s_asked && s_ok) go(ECHO_ON);
        break;
    case ECHO_ON:
        command("ATE1\r", false, now);
        if (s_asked && s_ok) finish(true);
        break;
    case END: break;
    }
    /* The start messages of the modem can hold ERROR, and AT is asked again. */
    const bool refused = s_error && s_asked && s_step > QUIET && s_step != END;
    if (s_step != END && (refused || now - s_began_us >= (int64_t)s_step_info[s_step].seconds * SECOND)) {
        printf("modem: FAIL: %s: %s\n", s_step_info[s_step].name, refused ? "error" : "no answer");
        finish(false);
    }
    return s_step != END;
}
