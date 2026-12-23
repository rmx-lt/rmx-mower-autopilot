#include "sim_gnss.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gnss_seal.h"

bool sim_gnss_connected = true, sim_gnss_damaged;
const char *sim_gnss_kind = "SINGLE";
double sim_gnss_latitude = 12.34567891, sim_gnss_longitude = -45.67891234, sim_gnss_speed, sim_gnss_speed_deviation = 0.04, sim_gnss_track = 271.5, sim_gnss_correction_age;
int sim_gnss_refused;

static char s_line[128], s_out[4096];
static size_t s_line_size, s_out_size;
static double s_period; /* 0: silent */
static int64_t s_next_us;

void sim_gnss_restart(void)
{
    s_period = 0;
    s_line_size = s_out_size = 0;
}

static void say(const char *text)
{
    const size_t size = strlen(text);
    if (s_out_size + size > sizeof s_out) return;
    memcpy(s_out + s_out_size, text, size);
    s_out_size += size;
}

static void obey(void)
{
    char answer[256];
    s_line[s_line_size] = 0;
    s_line_size = 0;
    if (!s_line[0]) return;
    double period = 0;
    const bool known = strcmp(s_line, "UNLOG") == 0 || (strncmp(s_line, "BESTNAVA ", 9) == 0 && (period = atof(s_line + 9)) > 0);
    if (known) s_period = period;
    else sim_gnss_refused++;
    snprintf(answer, sizeof answer, "$command,%s,response: %s*00\r\n", s_line, known ? "OK" : "PARSING FAILD");
    say(answer);
}

void sim_gnss_take(const char *data, size_t size)
{
    for (size_t i = 0; sim_gnss_connected && i < size; i++) {
        if (data[i] == '\n') obey();
        else if (data[i] != '\r' && s_line_size < sizeof s_line - 1) s_line[s_line_size++] = data[i];
    }
}

static void measure(void)
{
    char text[400], line[420];
    snprintf(text, sizeof text,
             "BESTNAVA,97,GPS,FINE,2190,364622000,0,0,18,9;%s,%s,%.11f,%.11f,60.2103,-8.4923,WGS84,0.0300,0.0400,0.0900,\"0\",%.3f,0.000,"
             "47,28,28,0,16,12,02,09,%s,%s,0.000,0.000,%.4f,%.6f,0.0015,0.0200,%.4f",
             sim_gnss_kind ? "SOL_COMPUTED" : "INSUFFICIENT_OBS", sim_gnss_kind ? sim_gnss_kind : "NONE", sim_gnss_latitude, sim_gnss_longitude,
             sim_gnss_correction_age, sim_gnss_kind ? "SOL_COMPUTED" : "INSUFFICIENT_OBS", sim_gnss_kind ? "DOPPLER_VELOCITY" : "NONE",
             sim_gnss_speed, sim_gnss_track, sim_gnss_speed_deviation);
    gnss_seal(line, sizeof line, text);
    if (sim_gnss_damaged) line[80] ^= 1;
    say(line);
}

size_t sim_gnss_give(char *out, size_t size, int64_t now_us)
{
    if (!sim_gnss_connected) return 0;
    if (s_period && now_us >= s_next_us) {
        measure();
        s_next_us = now_us + (int64_t)(s_period * 1e6);
    }
    if (size > s_out_size) size = s_out_size;
    memcpy(out, s_out, size);
    memmove(s_out, s_out + size, s_out_size -= size);
    return size;
}
