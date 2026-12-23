#include "sim_gnss.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "gnss_seal.h"
#include "rtcm.h"
#include "sim.h"

bool sim_gnss_connected = true, sim_gnss_damaged;
const char *sim_gnss_kind = "SINGLE";
double sim_gnss_latitude = 12.34567891, sim_gnss_longitude = -45.67891234, sim_gnss_speed, sim_gnss_speed_deviation = 0.04, sim_gnss_track = 271.5, sim_gnss_correction_age;
int sim_gnss_refused, sim_gnss_corrections, sim_gnss_broken_corrections;
uint32_t sim_gnss_sum;
bool sim_gnss_drives;
double sim_axle_latitude = 12.34567891, sim_axle_longitude = -45.67891234, sim_axle_heading = 30;

static char s_line[128], s_out[4096];
static size_t s_line_size, s_out_size;
static uint8_t s_correction[1029];
static size_t s_correction_size;
static double s_period, s_gga_period; /* 0: silent */
static int64_t s_next_us, s_next_gga_us;

void sim_gnss_restart(void)
{
    s_period = s_gga_period = 0;
    s_line_size = s_out_size = s_correction_size = 0;
}

static void say(const char *text)
{
    const size_t size = strlen(text);
    if (s_out_size + size > sizeof s_out) return;
    memcpy(s_out + s_out_size, text, size);
    s_out_size += size;
}

void sim_gnss_start(void)
{
    sim_gnss_restart();
    say("$devicename,COM2*64\r\n");
}

static void obey(void)
{
    char answer[256];
    s_line[s_line_size] = 0;
    s_line_size = 0;
    if (!s_line[0]) return;
    const bool stop = strcmp(s_line, "UNLOG") == 0, gga = strncmp(s_line, "GNGGA ", 6) == 0;
    const double period = gga ? atof(s_line + 6) : strncmp(s_line, "BESTNAVA ", 9) == 0 ? atof(s_line + 9) : 0;
    const bool known = stop || period > 0;
    if (stop) s_period = s_gga_period = 0;
    else if (!known) sim_gnss_refused++;
    else *(gga ? &s_gga_period : &s_period) = period;
    snprintf(answer, sizeof answer, "$command,%s,response: %s*00\r\n", s_line, known ? "OK" : "PARSING FAILD");
    say(answer);
}

/* The bytes of a correction. Whatever comes before its end is a part of it, also a command. */
static bool take_correction(uint8_t byte)
{
    if (!s_correction_size && byte != 0xD3) return false;
    s_correction[s_correction_size++] = byte;
    if (s_correction_size < 3) return true;
    const size_t body = 3 + ((s_correction[1] & 3) << 8 | s_correction[2]);
    if (s_correction_size < body + 3) return true;
    s_correction_size = 0;
    if (rtcm_checksum(s_correction, body) == (uint32_t)(s_correction[body] << 16 | s_correction[body + 1] << 8 | s_correction[body + 2])) {
        sim_gnss_corrections++;
        sim_gnss_sum = sim_gnss_sum * 31 + rtcm_sum(0, s_correction, body + 3);
    } else {
        sim_gnss_broken_corrections++;
    }
    return true;
}

void sim_gnss_take(const char *data, size_t size)
{
    for (size_t i = 0; sim_gnss_connected && i < size; i++) {
        if (take_correction(data[i])) continue;
        if (data[i] == '\n') obey();
        else if (data[i] != '\r' && s_line_size < sizeof s_line - 1) s_line[s_line_size++] = data[i];
    }
}

/* 0.15 m of wheel radius, 66 turns of the motor for one of the wheel, 0.375 m between the wheels, the antenna 0.18 m in front.
 * The speed is the mean since the last measurement, so it is late, as in the real module. */
static void drive(void)
{
    static double before[2], old_latitude, old_longitude;
    static bool started;
    const double rad = M_PI / 180, north = 111195, east = north * cos(sim_axle_latitude * rad);
    double way[2];
    for (int i = 0; i < 2; i++) {
        way[i] = started ? (sim_shaft[i].turns - before[i]) / 66 * M_PI * 0.3 : 0;
        before[i] = sim_shaft[i].turns;
    }
    const double turn = (way[1] - way[0]) / 0.375, middle = sim_axle_heading * rad - turn / 2, forward = (way[0] + way[1]) / 2;
    sim_axle_latitude += forward * cos(middle) / north;
    sim_axle_longitude += forward * sin(middle) / east;
    sim_axle_heading -= turn / rad;
    sim_gnss_latitude = sim_axle_latitude + 0.18 * cos(sim_axle_heading * rad) / north;
    sim_gnss_longitude = sim_axle_longitude + 0.18 * sin(sim_axle_heading * rad) / east;
    const double x = (sim_gnss_longitude - old_longitude) * east, y = (sim_gnss_latitude - old_latitude) * north;
    if (started) {
        sim_gnss_speed = hypot(x, y) / s_period;
        sim_gnss_track = fmod(atan2(x, y) / rad + 360, 360);
    }
    old_latitude = sim_gnss_latitude;
    old_longitude = sim_gnss_longitude;
    started = true;
}

static void measure(void)
{
    if (sim_gnss_drives) drive();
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

static double minutes(double degrees)
{
    const double whole = floor(fabs(degrees));
    return whole * 100 + (fabs(degrees) - whole) * 60;
}

static void tell_place(void)
{
    char text[120], line[130];
    if (sim_gnss_kind) {
        snprintf(text, sizeof text, "GNGGA,120000.00,%013.8f,%c,%014.8f,%c,1,28,0.6,60.2103,M,-8.4923,M,,", minutes(sim_gnss_latitude),
                 sim_gnss_latitude < 0 ? 'S' : 'N', minutes(sim_gnss_longitude), sim_gnss_longitude < 0 ? 'W' : 'E');
    } else {
        strcpy(text, "GNGGA,,,,,,0,,,,,,,,");
    }
    uint8_t sum = 0;
    for (const char *c = text; *c; c++) sum ^= (uint8_t)*c;
    snprintf(line, sizeof line, "$%s*%02X\r\n", text, sum);
    say(line);
}

size_t sim_gnss_give(char *out, size_t size, int64_t now_us)
{
    if (!sim_gnss_connected) return 0;
    if (s_period && now_us >= s_next_us) {
        measure();
        s_next_us = now_us + (int64_t)(s_period * 1e6);
    }
    if (s_gga_period && now_us >= s_next_gga_us) {
        tell_place();
        s_next_gga_us = now_us + (int64_t)(s_gga_period * 1e6);
    }
    if (size > s_out_size) size = s_out_size;
    memcpy(out, s_out, size);
    memmove(s_out, s_out + size, s_out_size -= size);
    return size;
}
