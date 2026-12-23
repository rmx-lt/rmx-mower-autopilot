#include "sim_caster.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lwip/netdb.h"
#include "modem_session.h"
#include "rtcm.h"
#include "sim_gateway.h"

sim_caster_does_t sim_caster;
const char *sim_caster_login = "";
int sim_caster_tries, sim_caster_places, sim_caster_corrections;
double sim_caster_try_s[100];
bool sim_caster_open;
char sim_caster_heard[4096];
unsigned sim_caster_sent, sim_caster_received;
uint32_t sim_caster_sum;

static uint8_t s_out[8192];
static size_t s_size, s_ends[64]; /* of the corrections in s_out */
static uint32_t s_sums[64];
static int s_waiting; /* of them */
static uint32_t s_random = 1;
static int64_t s_next_us;
static bool s_streams;

static bool line_works(void) { return modem_session_is_connected() && !sim_internet_dead; }

static unsigned choose(unsigned below)
{
    s_random = s_random * 1103515245 + 12345;
    return (s_random >> 16) % below;
}

int sim_getaddrinfo(const char *host, const char *port, const struct addrinfo *wanted, struct addrinfo **out)
{
    static struct addrinfo found = {AF_INET, SOCK_STREAM};
    if (sim_caster_tries < 100) sim_caster_try_s[sim_caster_tries] = esp_timer_get_time() / 1e6;
    sim_caster_tries++;
    vTaskDelay(line_works() ? 100 : 5000);
    *out = &found;
    return line_works() ? 0 : -1;
}

void sim_freeaddrinfo(struct addrinfo *list) {}

int sim_socket(void)
{
    if (sim_caster_open) abort(); /* only one at a time */
    s_size = s_waiting = sim_caster_places = 0;
    s_streams = false;
    sim_caster_heard[0] = 0;
    return SIM_CASTER_SOCKET;
}

int sim_connect(int fd)
{
    errno = EINPROGRESS;
    return -1;
}

int sim_caster_select(double limit_s)
{
    const bool works = line_works() && sim_caster != SIM_CASTER_GONE;
    vTaskDelay(works ? 100 : limit_s * 1000);
    return sim_caster_open = works;
}

int sim_getsockopt(int fd, int *value, socklen_t *size) { return *value = 0; }

static void say(const void *data, size_t size)
{
    if (s_size + size > sizeof s_out) abort();
    memcpy(s_out + s_size, data, size);
    s_size += size;
}

static void say_text(const char *text) { say(text, strlen(text)); }

static void correct(unsigned body, bool good)
{
    uint8_t frame[1029] = {0xD3, body >> 8, body};
    for (unsigned i = 0; i < body; i++) frame[3 + i] = choose(4) ? choose(256) : (uint8_t)"\xD3\r\n$#"[choose(5)];
    const uint32_t sum = rtcm_checksum(frame, 3 + body) ^ !good;
    for (int i = 0; i < 3; i++) frame[3 + body + i] = sum >> (16 - 8 * i);
    say(frame, 6 + body);
    if (!good) return;
    s_sums[s_waiting] = rtcm_sum(0, frame, 6 + body);
    s_ends[s_waiting++] = s_size;
}

int sim_send(int fd, const void *data, size_t size)
{
    if (!line_works()) return size; /* the buffers of the IP stack take it */
    if (!sim_caster_open) return -1;
    sim_caster_received += size;
    if (strlen(sim_caster_heard) + size >= sizeof sim_caster_heard) memset(sim_caster_heard, 0, sizeof sim_caster_heard);
    strncat(sim_caster_heard, data, size);
    for (size_t i = 0; i + 4 <= size; i++) sim_caster_places += memcmp((const char *)data + i, "GGA,", 4) == 0;
    const char *const login = strstr(sim_caster_heard, "Basic ");
    if (s_streams) return size;
    if (sim_caster == SIM_CASTER_NO_MOUNTPOINT) say_text("SOURCETABLE 200 OK\r\nServer: test\r\n\r\nSTR;OTHER\r\nENDSOURCETABLE\r\n");
    else if (sim_caster == SIM_CASTER_BUSY) say_text("HTTP/1.0 503 Service Unavailable\r\n\r\n");
    else if (sim_caster == SIM_CASTER_CLOSES) sim_caster_open = false;
    else if (sim_caster == SIM_CASTER_NO_ANSWER) return size;
    else if (!login || strncmp(login + 6, sim_caster_login, strlen(sim_caster_login)) != 0) say_text("HTTP/1.0 401 Unauthorized\r\nWWW-Authenticate: Basic realm=\"M\"\r\n\r\n");
    else {
        say_text("ICY 200 OK\r\n\r\n");
        s_streams = true;
        s_next_us = esp_timer_get_time() + 1000000;
    }
    return size;
}

int sim_recv(int fd, void *out, size_t size)
{
    for (int i = 0; i < 50; i++) {
        if (!line_works()) s_size = s_waiting = 0;
        const int64_t now = esp_timer_get_time();
        if (s_streams && line_works() && sim_caster == SIM_CASTER_STREAMS && now >= s_next_us) {
            s_next_us = now + 1000000;
            correct(choose(40), true);
            say_text("\r\nUNLOG\r\n"); /* a text that the module would obey */
            correct(choose(300), false);
            correct(choose(700), true);
            if (!choose(10)) correct(1023, true);
        }
        if (s_size) {
            size_t part = 1 + choose(400);
            if (part > s_size) part = s_size;
            if (part > size) part = size;
            memcpy(out, s_out, part);
            int whole = 0;
            while (whole < s_waiting && s_ends[whole] <= part) whole++;
            sim_caster_corrections += whole;
            for (int k = 0; k < whole; k++) sim_caster_sum = sim_caster_sum * 31 + s_sums[k];
            memmove(s_sums, s_sums + whole, sizeof *s_sums * (s_waiting - whole));
            memmove(s_ends, s_ends + whole, sizeof *s_ends * (s_waiting -= whole));
            for (int k = 0; k < s_waiting; k++) s_ends[k] -= part;
            memmove(s_out, s_out + part, s_size -= part);
            sim_caster_sent += part;
            return part;
        }
        if (!sim_caster_open) return 0;
        vTaskDelay(10);
    }
    errno = EAGAIN;
    return -1;
}

int sim_closesocket(int fd)
{
    sim_caster_open = false;
    return 0;
}
