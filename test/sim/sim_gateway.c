#include "sim_gateway.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bridge_frame.h"

#define BYTES_PER_MS 12 /* 115200 baud */
#define TO_MODEM 8192

bool sim_gateway_connected = true, sim_modem_on = true, sim_radio_on = true, sim_modem_wrong;
const char *sim_gateway_version = "rmx-mower-gateway,1.0.0,14d02ee";
int sim_radio_steps, sim_gateway_questions, sim_gateway_pauses, sim_gateway_lost, sim_gateway_damaged, sim_gateway_damage;

typedef struct { uint8_t data[1 << 17]; size_t from, to; } pipe_t;
static pipe_t s_wire, s_to_modem, s_from_modem; /* s_wire: to the mower */
static bridge_frame_reader_t s_reader;
static bool s_paused, s_echo = true, s_receiving;
static int s_press_ms, s_pressed_ms, s_start_ms, s_stop_ms;
static char s_line[128];
static size_t s_line_size, s_file_size, s_file_left;
static uint8_t s_file[20000];

static size_t count(const pipe_t *p) { return p->to - p->from; }
static void put(pipe_t *p, const void *data, size_t size)
{
    for (size_t i = 0; i < size; i++) p->data[p->to++ % sizeof p->data] = ((const uint8_t *)data)[i];
}
static uint8_t get(pipe_t *p) { return p->data[p->from++ % sizeof p->data]; }

static void frame(bridge_frame_channel_t channel, const void *payload, size_t size)
{
    uint8_t wire[BRIDGE_FRAME_WIRE];
    const size_t length = bridge_frame_write(channel, payload, size, wire);
    if (sim_gateway_damage > 0) {
        sim_gateway_damage--;
        wire[length / 2] ^= wire[length / 2] == 0x10 ? 0x20 : 0x10;
    }
    if (sim_gateway_connected) put(&s_wire, wire, length);
}

static void message(uint8_t type, const void *body, size_t size)
{
    uint8_t text[BRIDGE_FRAME_PAYLOAD] = {type};
    memcpy(text + 1, body, size);
    frame(BRIDGE_FRAME_CONTROL, text, 1 + size);
}

static void status(void) { message(3, &(uint8_t){(sim_modem_on ? 1 : 0) | (sim_radio_on ? 4 : 0)}, 1); }

static void say(const char *text) { put(&s_from_modem, text, strlen(text)); }

static void modem_line(void)
{
    s_line[s_line_size] = 0;
    s_line_size = 0;
    if (s_echo) {
        say(s_line);
        say("\r");
    }
    if (strncmp(s_line, "AT+CFTRANRX=", 12) == 0) {
        s_file_left = strtoul(strchr(s_line, ',') + 1, NULL, 10);
        s_file_size = 0;
        s_receiving = true;
        say("\r\n>");
    } else if (strncmp(s_line, "AT+CFTRANTX=", 12) == 0) {
        say("\r\n");
        for (size_t at = 0; at < s_file_size;) {
            char head[40];
            const size_t part = s_file_size - at < 1024 ? s_file_size - at : 1024;
            snprintf(head, sizeof head, "+CFTRANTX: DATA,%u\r\n", (unsigned)part);
            say(head);
            put(&s_from_modem, s_file + at, part);
            say("\r\n");
            at += part;
        }
        say("+CFTRANTX: 0\r\n\r\nOK\r\n");
    } else if (strncmp(s_line, "AT", 2) == 0) {
        if (strcmp(s_line, "ATE0") == 0) s_echo = false;
        if (strcmp(s_line, "ATE1") == 0) s_echo = true;
        say("\r\nOK\r\n");
    } else {
        say("\r\nERROR\r\n");
    }
}

static void modem_take(uint8_t c)
{
    if (s_receiving) {
        s_file[s_file_size++] = c;
        if (--s_file_left) return;
        s_receiving = false;
        if (sim_modem_wrong) s_file[s_file_size / 2] ^= 1;
        say("\r\nOK\r\n");
    } else if (c == '\r') {
        modem_line();
    } else if (s_line_size < sizeof s_line - 1) {
        s_line[s_line_size++] = c;
    }
}

void sim_gateway_take(const void *data, size_t size)
{
    if (!sim_gateway_connected) return;
    for (size_t i = 0; i < size; i++) {
        bridge_frame_t f;
        const bridge_frame_result_t result = bridge_frame_read(&s_reader, ((const uint8_t *)data)[i], &f);
        sim_gateway_damaged += result == BRIDGE_FRAME_DAMAGED;
        if (result != BRIDGE_FRAME_WHOLE) continue;
        if (f.channel == BRIDGE_FRAME_MODEM) {
            const size_t fits = TO_MODEM - count(&s_to_modem);
            if (f.size > fits) sim_gateway_lost += f.size - fits;
            put(&s_to_modem, f.payload, f.size < fits ? f.size : fits);
        } else if (f.payload[0] == 2 && f.size == 1) {
            status();
        } else if (f.payload[0] == 4 && f.size == 3 && f.payload[1] == 2) {
            sim_radio_steps += sim_modem_on && sim_radio_on != f.payload[2];
            sim_radio_on = f.payload[2];
            status();
        } else if (f.payload[0] == 5 && f.size == 3) {
            s_pressed_ms = s_press_ms = f.payload[1] | f.payload[2] << 8;
        } else if (f.payload[0] == 9 && f.size == 1) {
            sim_gateway_questions++;
            if (sim_gateway_version) message(10, sim_gateway_version, strlen(sim_gateway_version));
        }
    }
}

bool sim_gateway_waiting(void) { return count(&s_wire) > 0; }

size_t sim_gateway_give(void *out, size_t size)
{
    size_t got = 0;
    while (got < size && count(&s_wire)) ((uint8_t *)out)[got++] = get(&s_wire);
    return got;
}

void sim_gateway_restart(void)
{
    s_to_modem.from = s_to_modem.to;
    s_paused = false;
    sim_radio_on = true;
    message(1, "", 0);
}

void sim_gateway_step(void)
{
    if (s_press_ms && !--s_press_ms) {
        status();
        if (!sim_modem_on) s_start_ms = 1200;
        else if (s_pressed_ms >= 3000) s_stop_ms = 2000;
    }
    if (s_stop_ms && !--s_stop_ms) {
        sim_radio_steps += sim_radio_on;
        sim_modem_on = s_receiving = false;
        s_echo = true;
        status();
    }
    if (s_start_ms && !--s_start_ms) {
        sim_modem_on = true;
        sim_radio_steps += sim_radio_on;
        status();
        say("\r\n+CME ERROR: a start message\r\n");
    }
    for (int i = 0; i < BYTES_PER_MS && count(&s_to_modem); i++) {
        const uint8_t c = get(&s_to_modem);
        if (sim_modem_on) modem_take(c);
    }
    const size_t used = count(&s_to_modem);
    if (!s_paused && TO_MODEM - used <= 2048) {
        s_paused = true;
        sim_gateway_pauses++;
        message(7, "", 0);
    } else if (s_paused && used <= TO_MODEM / 2) {
        s_paused = false;
        message(8, "", 0);
    }
    uint8_t part[BYTES_PER_MS];
    size_t size = 0;
    while (size < sizeof part && count(&s_from_modem)) part[size++] = get(&s_from_modem);
    if (size) frame(BRIDGE_FRAME_MODEM, part, size);
}
