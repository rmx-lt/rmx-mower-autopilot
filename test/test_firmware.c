/* The firmware on a simulated mower: typed commands in, shaft movement and console text out. */
#include <math.h>
#include <string.h>
#include <time.h>
#include "battery.h"
#include "battery_last.h"
#include "certificate.h"
#include "certificate_edit.h"
#include "certificate_name.h"
#include "certificate_new.h"
#include "certificate_text.h"
#include "cJSON.h"
#include "check.h"
#include "control.h"
#include "certificate_login.h"
#include "control_receive.h"
#include "control_borrow.h"
#include "crash_report.h"
#include "psa/crypto.h"
#include "control_local.h"
#include "control_start.h"
#include "corrections.h"
#include "corrections_start.h"
#include "direct_link.h"
#include "drive_test.h"
#include "enrollment_login.h"
#include "enrollment_page.h"
#include "enrollment_start.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "gnss.h"
#include "gnss_correction.h"
#include "gnss_gga.h"
#include "gnss_start.h"
#include "gateway_link_data.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "gateway_link_radio.h"
#include "gateway_link_start.h"
#include "gateway_link_version.h"
#include "internet.h"
#include "internet_clock.h"
#include "internet_pause.h"
#include "internet_start.h"
#include "logbook_level.h"
#include "logbook_secret.h"
#include "logbook_start.h"
#include "modem_test.h"
#include "motion.h"
#include "motion_control_bus.h"
#include "motion_report.h"
#include "motion_silence.h"
#include "motion_duty.h"
#include "motion_start.h"
#include "nvs.h"
#include "server_link.h"
#include "server_link_start.h"
#include "sim.h"
#include "sim_broker.h"
#include "sim_caster.h"
#include "sim_gnss.h"
#include "sim_firmware.h"
#include "sim_gateway.h"
#include "sim_server.h"
#include "storage_boot.h"
#include "storage_caster.h"
#include "storage_caster_edit.h"
#include "storage_certificate.h"
#include "storage_edit.h"
#include "storage_identity.h"
#include "storage_list.h"
#include "storage_log.h"
#include "storage_password.h"
#include "storage_password_edit.h"
#include "storage_settings.h"
#include "system_meter.h"
#include "test_sequence.h"

static bool said(const char *text) { return strstr(sim_output(), text) != NULL; }

#define SAID(text) do { if (!said(text)) { fprintf(stderr, "%s", sim_output()); CHECK(said(text)); } } while (0)

static void type(const char *line, double seconds)
{
    sim_clear();
    sim_type(line);
    sim_run(seconds);
}

static bool heard(const char *text) { return strstr(sim_link_output(), text) != NULL; }

#define HEARD(text) do { if (!heard(text)) { fprintf(stderr, "%s", sim_link_output()); CHECK(heard(text)); } } while (0)

static int s_command;

/* name and parameters of a command, for example "blade\",\"on\":true" without the last quote */
static void command(const char *cmd)
{
    static char text[4096];
    sim_clear();
    snprintf(text, sizeof text, "{\"type\":\"cmd\",\"data\":{\"id\":\"c%d\",\"cmd\":\"%s}}", ++s_command, cmd);
    sim_link_send(text);
    sim_run(0.03);
}

/* Setpoints ten times per second, as the phone sends them. */
static void steer(double v, double w, double seconds)
{
    static int seq;
    for (int i = 0; i < seconds * 10; i++) {
        char text[128];
        snprintf(text, sizeof text, "{\"type\":\"drive\",\"data\":{\"seq\":%d,\"v\":%g,\"w\":%g}}", ++seq, v, w);
        sim_link_send(text);
        sim_run(0.1);
    }
}

/* The text between quotes of JSON, from a part of a certificate file */
static void send_part(const char *file, int part, int parts, size_t from, size_t size)
{
    static char cmd[4000];
    char *pem = read_certificate(file);
    int at = snprintf(cmd, sizeof cmd, "cert\",\"part\":%d,\"parts\":%d,\"data\":\"", part, parts);
    for (size_t i = from; i < from + size && pem[i]; i++) {
        if (pem[i] == '\n') cmd[at++] = '\\';
        cmd[at++] = pem[i] == '\n' ? 'n' : pem[i];
    }
    strcpy(cmd + at, "\"");
    free(pem);
    command(cmd);
}

static void send_certificate(const char *file)
{
    char *pem = read_certificate(file);
    const int parts = (strlen(pem) + 2047) / 2048;
    free(pem);
    for (int i = 1; i <= parts; i++) send_part(file, i, parts, (i - 1) * 2048, 2048);
}

static bool all_off(void) { return sim_power(0) == 0 && sim_power(1) == 0 && sim_power(2) == 0; }

/* Until the motion task waits for its next round, so that a round fails as a whole */
static void end_round(void)
{
    const int64_t before = sim_read_us[MOTION_BLADE][2];
    while (sim_read_us[MOTION_BLADE][2] == before || esp_timer_get_time() - sim_read_us[MOTION_BLADE][2] < 5000) sim_run(0.001);
}

#define PER_M (66 / (3.14159 * 0.30)) /* turns of a wheel motor for 1 m */

static void motor_tests(void)
{
    motion_status_t m;

    type("stop", 0.5);
    type("status", 0.5);
    SAID("read errors 0, longest cycle 20.0 ms, longest round 4.7 ms");

    /* The bus carries little, and a pair is close enough for 150 turns per second. */
    const struct { int rounds; double cycle; } rate[] = {{20, 50}, {100, 10}, {50, 20}};
    for (int i = 0; i < 3; i++) {
        char line[32];
        snprintf(line, sizeof line, "set rounds_per_s %d", rate[i].rounds);
        type(line, 0.5);
        type("drive 0.6 0 2000 6", 3.5);
        for (int k = 0; k < 200; k++) {
            CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);
            CHECK_NEAR(sim_shaft[1].speed, 0.6 * PER_M, 1);
            CHECK_NEAR(sim_shaft[2].speed, 2000 / 60.0, 1);
            motion_read(&m);
            for (int s = 0; s < 3; s++) CHECK_NEAR(m.speed[s], sim_shaft[s].speed, 0.5);
            sim_run(0.01);
        }
        printf("%d rounds per second: longest cycle %.2f ms, longest round %.2f ms\n", rate[i].rounds, m.cycle_max_ms, m.round_max_ms);
        CHECK_NEAR(m.cycle_max_ms, rate[i].cycle, 0.1);
        CHECK_NEAR(m.round_max_ms, 7.34, 0.1);
        for (int s = 0; s < 3; s++) {
            const int64_t *t = sim_read_us[s];
            const int64_t apart = t[2] - t[1] < t[1] - t[0] ? t[2] - t[1] : t[1] - t[0];
            CHECK(apart > 2000 && apart < 3330);
        }
        sim_run(4);
        SAID("PASS");
    }

    motion_read(&m);
    double start[3];
    for (int s = 0; s < 3; s++) start[s] = sim_shaft[s].turns - m.turns[s];
    for (int sign = 1; sign >= -1; sign -= 2) {
        type(sign > 0 ? "duty 100 100 100 5" : "duty -100 -100 -100 5", 4);
        motion_read(&m);
        for (int s = 0; s < 3; s++) CHECK(fabs(m.speed[s] - sim_shaft[s].speed) < 0.5 && m.speed[s] * sign > sim_shaft[s].full - 1);
        sim_run(5);
        motion_read(&m);
        for (int s = 0; s < 3; s++) CHECK_NEAR(sim_shaft[s].turns - m.turns[s], start[s], 0.1);
    }

    /* Without the tolerance: one failed reading changes nothing, and four failed rounds are not a fault.
     * The firmware reads each encoder once more after a failed one. */
    type("set bus_silence_s 0", 0.2);
    type("drive 0.6 0 2000 20", 4);
    end_round();
    motion_read(&m);
    const motion_status_t before = m;
    sim_failed_reads = 1;
    sim_run(0.02);
    motion_read(&m);
    CHECK(m.read_errors == before.read_errors + 1 && m.speed[0] == before.speed[0]);
    for (int s = 0; s < 3; s++) CHECK_NEAR(sim_power(s), before.duty[s], 1);
    end_round();
    sim_failed_reads = 4 * 4;
    sim_run(0.12);
    motion_read(&m);
    CHECK(sim_failed_reads == 0 && m.read_errors == before.read_errors + 5 && m.fault == MOTION_OK && m.bus_ready);
    for (int s = 0; s < 3; s++) CHECK_NEAR(m.speed[s], sim_shaft[s].speed, 0.5);
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);

    /* The fifth one is, and no motor starts by itself. */
    end_round();
    sim_failed_reads = 5 * 4;
    sim_run(0.08);
    CHECK(!all_off());
    sim_run(0.03);
    CHECK(all_off());
    sim_run(3);
    SAID("(i2c)");
    CHECK(all_off());

    type("duty 50 50 50 5", 2);
    end_round();
    sim_disturbed_writes = 2;
    sim_run(0.03);
    CHECK(all_off());
    sim_run(3);
    SAID("(i2c)");

    /* One round with readings that are too far apart changes nothing. Always too far apart is a fault. */
    type("drive 0.6 0 2000 20", 4);
    end_round();
    motion_read(&m);
    const motion_status_t last = m;
    sim_driver_us = 250;
    sim_run(0.025);
    sim_driver_us = 50;
    motion_read(&m);
    CHECK(m.read_errors == last.read_errors + 3 && m.bus_ready);
    for (int s = 0; s < 3; s++) CHECK(m.speed[s] == last.speed[s]);
    sim_run(0.2);
    motion_read(&m);
    CHECK(m.read_errors == last.read_errors + 3 && !all_off());
    end_round();
    sim_driver_us = 250;
    sim_run(0.08);
    CHECK(!all_off());
    sim_run(0.03);
    CHECK(all_off());
    sim_run(3);
    SAID("(i2c)");
    CHECK(all_off());
    sim_driver_us = 50;
    sim_run(1);

    /* A device holds the bus until the clock pulses free it, and the outputs are off for them. */
    type("duty 50 50 50 5", 2);
    sim_sda_stuck = true;
    sim_run(0.1);
    CHECK(!sim_sda_stuck && !all_off() && sim_clocks_while_on == 0);
    sim_run(6);
    SAID("PASS");

    type("duty 100 100 100 5", 2);
    type("stop", 0.05);
    CHECK(all_off());
    sim_run(3);

    /* Every second round fails, and the wheels stop suddenly: no turns are guessed, so the stall is seen. */
    type("duty 100 100 0 5", 2);
    sim_shaft[0].blocked = sim_shaft[1].blocked = true;
    for (int i = 0; i < 5; i++) {
        end_round();
        sim_failed_reads = 3;
        sim_run(0.04);
    }
    motion_read(&m);
    CHECK_NEAR(m.speed[0], 0, 0.1);
    CHECK_NEAR(m.speed[1], 0, 0.1);
    sim_run(1);
    SAID("motor_stall");
    CHECK(all_off());
    sim_shaft[0].blocked = sim_shaft[1].blocked = false;
}

/* ---- a silent I2C bus */

static struct { float forward, turn, blade; } s_wanted;

/* The commands of a person, every 5 ms */
static void hold(double seconds)
{
    for (int i = 0; i < (int)(seconds * 200 + 0.5); i++) {
        motion_drive(s_wanted.forward, s_wanted.turn, s_wanted.blade);
        sim_run(0.005);
    }
}

static void want(float forward, float turn, float blade)
{
    s_wanted.forward = forward;
    s_wanted.turn = turn;
    s_wanted.blade = blade;
}

/* Until the drive is steady. It clears what the test before left. */
static void steady_drive(float forward, float turn, float blade)
{
    sim_bus_broken = false;
    motion_stop();
    sim_run(1.5);
    want(forward, turn, blade);
    hold(4);
    sim_clear();
}

static double s_power[3];
static void remember(void) { for (int s = 0; s < 3; s++) s_power[s] = sim_power(s); }
static bool same_power(double within)
{
    for (int s = 0; s < 3; s++) if (fabs(sim_power(s) - s_power[s]) > within) { fprintf(stderr, "power %.2f %.2f %.2f, before %.2f %.2f %.2f\n%s", sim_power(0), sim_power(1), sim_power(2), s_power[0], s_power[1], s_power[2], sim_output()); return false; }
    return true;
}

/* The part control ends a fault at once, so only the log keeps it. */
static bool fault(void) { return said("I2C failed") || said("does not turn"); }

/* ms until all outputs are off */
static int off_after(void)
{
    for (int ms = 0; ms < 2000; ms++) {
        if (all_off()) return ms;
        sim_run(0.001);
    }
    return 2000;
}

static int count_text(const char *text)
{
    int n = 0;
    for (const char *c = sim_output(); (c = strstr(c, text)); c++) n++;
    return n;
}

/* The log for the server keeps 200 characters of a line. */
static void check_length(void)
{
    for (const char *c = sim_output(); (c = strstr(c, " bus: ")); c++) CHECK(strcspn(c + 6, "\r\n") < 200);
}

/* Not in the middle of a motor command: that switches the outputs off. */
static void go_silent(void)
{
    end_round();
    sim_bus_broken = true;
}

static void bus_tolerance_tests(void)
{
    /* The person keeps driving: the last power stays, and nothing jerks after it. */
    steady_drive(0.6, 0, 2000);
    remember();
    go_silent();
    hold(0.01);
    remember();
    for (int i = 0; i < 98; i++) {
        hold(0.005);
        CHECK(same_power(0));
    }
    sim_bus_broken = false;
    for (int i = 0; i < 100; i++) {
        hold(0.005);
        CHECK(same_power(3));
    }
    CHECK(!fault());
    SAID("went on after 5");
    check_length();

    /* Also in the middle of a ramp: it goes on where it was. */
    steady_drive(0, 0, 0);
    want(0.8, 0, 0);
    hold(0.15);
    remember();
    go_silent();
    hold(0.5);
    CHECK(sim_power(0) > 5 && same_power(5));
    remember();
    sim_bus_broken = false;
    hold(0.03);
    CHECK(sim_power(0) > 5 && same_power(5));
    hold(2);
    CHECK_NEAR(sim_shaft[0].speed, 0.8 * PER_M, 1);

    /* 1 s is over: the fault, and nothing starts by itself. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    hold(0.97);
    CHECK(!all_off() && !fault());
    hold(0.06);
    CHECK(all_off() && said("I2C failed"));
    SAID("gave up after");
    SAID("PWM never");
    sim_bus_broken = false;
    sim_run(1);
    CHECK(all_off());

    /* A moved joystick waits for the bus. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    hold(0.01);
    remember();
    want(0.1, 0.5, 1000);
    hold(0.3);
    want(-0.6, 0, 2000);
    hold(0.3);
    CHECK(same_power(0));
    want(0.1, 0, 2000);
    sim_bus_broken = false;
    hold(2);
    CHECK_NEAR(sim_shaft[0].speed, 0.1 * PER_M, 1);

    /* A released joystick: all motors go off. The blade starts again when the bus answers. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    hold(0.3);
    want(0, 0, 2000);
    hold(0.015);
    CHECK(all_off());
    hold(0.2);
    CHECK(all_off());
    sim_bus_broken = false;
    hold(0.04);
    CHECK(sim_power(0) == 0 && sim_power(2) < 20);
    hold(3);
    CHECK(sim_power(0) == 0 && !fault());
    CHECK_NEAR(sim_shaft[2].speed, 2000 / 60.0, 1);
    SAID(", motors off after 2");

    /* The blade is switched off while the wheels drive: all motors go off, and only the wheels start again, with the ramp. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    hold(0.3);
    want(0.6, 0, 0);
    hold(0.015);
    CHECK(all_off());
    hold(0.2);
    sim_bus_broken = false;
    hold(0.04);
    CHECK(sim_power(0) < 25 && sim_power(2) == 0);
    hold(2);
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);
    CHECK(sim_power(2) == 0 && !fault());

    /* A blade that was wanted only during the silence, and then not */
    steady_drive(0.6, 0, 0);
    go_silent();
    hold(0.1);
    want(0.6, 0, 2000);
    hold(0.1);
    CHECK(sim_power(0) > 10 && sim_power(2) == 0);
    want(0.6, 0, 0);
    hold(0.015);
    CHECK(all_off());

    /* Only the blade runs: a joystick at rest does not stop it, and switching it off does. */
    steady_drive(0, 0, 2000);
    go_silent();
    hold(0.5);
    CHECK(sim_power(2) > 20);
    want(0, 0, 0);
    hold(0.015);
    CHECK(all_off());
    sim_bus_broken = false;
    hold(1);
    CHECK(all_off() && !fault());

    /* The connection is lost: no command comes any more. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    sim_run(0.48);
    CHECK(!all_off());
    sim_run(0.04);
    CHECK(all_off());
    sim_bus_broken = false;
    sim_run(1);
    CHECK(all_off() && !fault());

    /* The program hangs during the silence. */
    steady_drive(0.6, 0, 2000);
    go_silent();
    hold(0.2);
    sim_hang_s = 0.4;
    hold(0.09);
    CHECK(!all_off());
    hold(0.03);
    CHECK(all_off());
    hold(0.3);
    CHECK(all_off());
    sim_bus_broken = false;
    hold(0.03);
    CHECK(sim_power(0) < 20);
    hold(2);
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);

    /* A shaft that stood just before the silence is no stall during it. */
    steady_drive(0.6, 0, 0);
    sim_shaft[0].blocked = true;
    hold(0.3);
    go_silent();
    hold(0.9);
    CHECK(!fault() && !all_off());
    sim_bus_broken = false;
    hold(1);
    SAID("shaft 0 gets power but does not turn");
    sim_shaft[0].blocked = false;
}

/* The longest time to the outputs off, for each moment of a round and for each kind of silence */
static void stop_time_tests(void)
{
    const char *const name[] = {"bus works", "nobody answers", "one encoder is gone", "time limits"};
    for (int kind = 0; kind < 4; kind++) {
        int longest[3] = {0};
        for (int how = 0; how < 3; how++) {
            for (int phase = 0; phase < 24; phase += 2) {
                for (int late = 0; late < (kind ? 3 : 1); late++) {
                    sim_bus_broken = false;
                    motion_stop();
                    sim_run(0.6);
                    want(0.4, 0, 2000);
                    hold(0.5);
                    sim_clear();
                    sim_run(phase * 0.001);
                    sim_bus_broken = kind == 1;
                    sim_no_contact[2] = kind == 2;
                    if (kind == 3) sim_late_messages = 100;
                    sim_run(late * 0.053);
                    if (how == 0) motion_stop();
                    else motion_drive(how == 1 ? 0 : 0.4, 0, how == 1 ? 2000 : 0);
                    if (!kind && how) continue; /* the ramp, as always */
                    const int ms = off_after();
                    if (ms > longest[how]) longest[how] = ms;
                    sim_no_contact[2] = false;
                    sim_late_messages = 0;
                }
            }
        }
        printf("%s: outputs off at most %d ms after a stop, %d ms after a released joystick, %d ms after the blade is switched off\n", name[kind], longest[0], longest[1], longest[2]);
        CHECK(longest[0] <= 25);
        /* With a time limit, the first silent message of a round takes 10 ms more. */
        for (int how = 1; how < 3; how++) CHECK(longest[how] <= (kind == 3 ? 35 : 25));
    }
    CHECK(sim_clocks_while_on == 0);
}

/* So that ten records are free again */
static void next_minute(void)
{
    motion_stop();
    sim_run(61);
}

static void bus_certainty_tests(void)
{
    next_minute();
    /* The PWM board refuses its address: no value can be wrong, so the outputs stay on. */
    steady_drive(0.6, 0, 2000);
    remember();
    sim_refused_writes = 1;
    for (int i = 0; i < 20; i++) {
        hold(0.005);
        CHECK(same_power(3));
    }
    CHECK(sim_refused_writes == 0);
    SAID("PWM, write");
    SAID("went on after");
    sim_refused_writes = 3;
    for (int i = 0; i < 40; i++) {
        hold(0.005);
        CHECK(same_power(3));
    }
    CHECK(sim_refused_writes == 0 && !fault());

    /* A command that broke off later: the outputs are off until the same command is complete. */
    end_round();
    sim_disturbed_writes = 1;
    int off = 0;
    for (int i = 0; i < 100; i++) {
        if (i % 5 == 0) motion_drive(0.6, 0, 2000);
        sim_run(0.001);
        if (all_off()) off++;
        else CHECK(same_power(4));
    }
    printf("a disturbed command: the outputs were off for %d ms\n", off);
    CHECK(off > 0 && off < 10);

    /* Two of them: the ramp */
    end_round();
    sim_disturbed_writes = 2;
    hold(0.045);
    CHECK(sim_power(0) < 20 && !fault());
    hold(2);
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);

    /* After a time limit, the driver of ESP-IDF can already have sent clock pulses. */
    sim_clear();
    sim_late_messages = 1;
    hold(0.05);
    CHECK(sim_power(0) < 20);
    hold(2);
    SAID("10.0");
    SAID("SDA 1, SCL 1");
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);

    /* A device holds SDA: the outputs are off before the clock pulses. */
    next_minute();
    steady_drive(0.6, 0, 2000);
    sim_sda_stuck = true;
    hold(0.05);
    CHECK(!sim_sda_stuck && sim_power(0) < 20);
    hold(2);
    SAID("SDA 0, SCL 1");
    CHECK(sim_clocks_while_on == 0);
    SAID(", motors off after ");
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);
    CHECK(sim_clocks_while_on == 0 && !fault());
}

static void bus_record_tests(void)
{
    next_minute();
    /* One failed message */
    steady_drive(0.6, 0, 2000);
    motion_control_bus_count_t before, after;
    motion_control_bus_read(&before);
    end_round();
    sim_failed_reads = 1;
    hold(0.1);
    motion_control_bus_read(&after);
    CHECK(after.failures == before.failures + 1 && after.failed[MOTION_CONTROL_BUS_LEFT] == before.failed[MOTION_CONTROL_BUS_LEFT] + 1);
    for (int i = 0; i < 5; i++) CHECK(after.messages[i] > before.messages[i] && (i == MOTION_CONTROL_BUS_LEFT || after.failed[i] == before.failed[i]));
    SAID("left, read, 0x108, 0.5");
    SAID("SDA 1, SCL 1. hub kept 0x40, PWM kept 0x20.");
    SAID("went on after");
    SAID("V, LTE o");
    CHECK(count_text("bus: failure") == 2);
    check_length();

    /* The hub alone */
    sim_clear();
    end_round();
    sim_hub_lost_power = true;
    hold(0.1);
    SAID("hub RESTARTED 0x00, PWM kept 0x20");
    SAID("went on after");

    /* The PWM board alone. It gets its setup, and the motors start with the ramp and without a fault. */
    sim_clear();
    end_round();
    sim_failed_reads = 1;
    sim_pwm_lost_power = true;
    hold(0.04);
    CHECK(sim_power(0) < 20 && sim_power(2) < 20);
    hold(2);
    SAID("hub kept 0x40, PWM RESTARTED 0x11");
    SAID(", motors off after ");
    CHECK(!fault());
    CHECK_NEAR(sim_shaft[0].speed, 0.6 * PER_M, 1);

    /* Both */
    sim_clear();
    end_round();
    sim_hub_lost_power = sim_pwm_lost_power = true;
    hold(0.1);
    SAID("hub RESTARTED 0x00, PWM RESTARTED 0x11");
    hold(2);

    next_minute();
    /* The PWM board restarted while its channel was open: it answers together with the hub, and still the record tells that the hub kept its channel. */
    steady_drive(0.6, 0, 2000);
    sim_refused_writes = 1;
    while (sim_refused_writes) sim_run(0.0005);
    sim_pwm_lost_power = true;
    hold(0.1);
    SAID("hub kept 0x00, PWM RESTARTED 0x11");
    hold(2);

    /* An encoder without a contact */
    steady_drive(0.6, 0, 2000);
    sim_no_contact[1] = true;
    hold(1.1);
    sim_no_contact[1] = false;
    SAID("right, read");
    SAID("right never");
    SAID("gave up after 99");
    CHECK(!said("left never") && !said("hub never") && !said("blade never"));
    type("bus", 0.1);
    SAID("messages/failed since the start: hub ");
    SAID("too far apart 0, failures ");

    /* Without a running motor there is a record too, and no fault. */
    motion_stop();
    sim_run(1);
    sim_clear();
    sim_bus_broken = true;
    sim_run(3);
    CHECK(count_text("bus: failure") == 2 && count_text("motor side does not answer") == 1);
    sim_bus_broken = false;
    sim_run(1);
    CHECK(!fault());

    /* Readings that are too far apart are no failure of the bus. */
    motion_control_bus_read(&before);
    sim_clear();
    sim_driver_us = 250;
    sim_run(0.05);
    sim_driver_us = 50;
    sim_run(0.1);
    motion_control_bus_read(&after);
    CHECK(after.apart > before.apart && after.failures == before.failures && !said("bus: failure"));

    /* Many failures: ten records in a minute, and the line of the minute counts the rest. */
    while (!said("minute, messages/failed")) sim_run(0.1);
    sim_run(0.1);
    sim_clear();
    for (int i = 0; i < 25; i++) {
        sim_failed_reads = 1;
        sim_run(0.5);
    }
    CHECK(count_text("bus: failure") == 20);
    sim_run(50);
    CHECK(count_text("minute, messages/failed") == 1);
    SAID("too far apart 0, failures 25, 15 without a record");
    check_length();
    sim_clear();
    sim_run(130);
    CHECK(!said("minute, messages/failed")); /* no motor ran, and nothing failed */
}

static void bus_tests(void)
{
    CHECK(motion_silence_init() == ESP_OK && motion_report_init() == ESP_OK);
    bus_tolerance_tests();
    bus_certainty_tests();
    bus_record_tests();
    stop_time_tests();

    /* The command for the lifted mower */
    next_minute();
    type("silence 2.1", 0.1);
    SAID("at most 2 s");
    type("silence 0", 0.1);
    SAID("at most 2 s");
    type("drive 0.2 0 0 4", 2);
    CHECK(sim_power(0) > 5);
    sim_type("silence 0.5");
    for (int i = 0; i < 60; i++) {
        sim_run(0.01);
        CHECK(sim_power(0) > 5);
    }
    SAID("silent for 0.5 s");
    sim_run(5);
    SAID("PASS");
    SAID("0x10d, 0.00 ms");
    type("drive 0.2 0 0 4", 2);
    type("silence 0.5", 0.1);
    type("stop", 0.05);
    CHECK(all_off());
    sim_run(1);
    type("drive 0.2 0 0 4", 2);
    type("silence 2", 0.9);
    CHECK(sim_power(0) > 5);
    sim_run(0.2);
    CHECK(all_off());
    sim_run(3);
    SAID("(i2c)");
    type("drive 0.2 0 0 4", 7);
    SAID("PASS");
}

static void run_all_sequences(void)
{
    const test_sequence_t *q;
    for (unsigned i = 0; (q = test_sequence_get(i)); i++) {
        double seconds = 3;
        for (unsigned s = 0; s < q->count; s++) seconds += q->steps[s].ms ? q->steps[s].ms / 1000.0 : 60;
        char line[32], result[48];
        snprintf(line, sizeof line, "run %s", q->name);
        snprintf(result, sizeof result, "RESULT %s: PASS", q->name);
        type(line, seconds);
        SAID(result);
        CHECK(all_off());
    }
}

static void certificate_tests(void)
{
    char name[CERTIFICATE_NAME_SIZE];
    /* Older firmware stored it in another place. No command over USB changes it. */
    CHECK(certificate_until() == 2087901296 && sim_has_old_certificate());
    certificate_name_read(name);
    CHECK(strcmp(name, "mower-01.direct.rmx.lt") == 0);
    type("cert", 1);
    SAID("not understood");
    type("help", 1);
    CHECK(!said("\ncert "));

    /* The mower answers for the name in the certificate. */
    uint8_t question[512] = "\0\1\1\0\0\1\0\0\0\0\0\0\10mower-01\6direct\3rmx\2lt\0\0\1\0\1";
    CHECK(sim_ask_name(question, 40) == 56 && question[3] == 0 && question[55] == 1);
    memcpy(question, "\0\1\1\0\0\1\0\0\0\0\0\0\10mower-77", 21);
    CHECK(sim_ask_name(question, 40) == 40 && question[3] == 5);
    CHECK(!sim_router_offered);
}

static void link_certificate_tests(void)
{
    char *old = read_certificate("mower"), *new = read_certificate("next");
    CHECK(sim_link_open(NULL));
    sim_run(0.1);
    HEARD("\"cert_until\":2087901296");
    CHECK(strcmp(sim_link_certificate(), old) == 0);

    /* Wrong parameters, and parts that are out of order */
    const char *const bad[] = {"cert\"", "cert\",\"part\":1,\"parts\":9,\"data\":\"x\"", "cert\",\"part\":3,\"parts\":2,\"data\":\"x\"",
                               "cert\",\"part\":1.5,\"parts\":2,\"data\":\"x\"", "cert\",\"part\":1,\"parts\":2,\"data\":\"\"",
                               "cert\",\"part\":1,\"parts\":2,\"data\":\"\xC4\x97\"", "cert\",\"part\":2,\"parts\":2,\"data\":\"x\""};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        command(bad[i]);
        HEARD("\"error\":\"bad_request\"");
    }
    send_part("next", 1, 2, 0, 2048);
    HEARD("\"ok\":true,\"state\":\"done\",\"result\":{\"part\":1}");
    send_part("next", 2, 3, 2048, 2048); /* another number of parts drops the first one */
    HEARD("bad_request");
    send_part("next", 2, 2, 2048, 2048);
    HEARD("bad_request");

    /* A certificate that is not usable leaves the old one. */
    const struct { const char *file, *why; } wrong[] = {{"mixed", "does not fit"}, {"other", "another name"}, {"ca", "not readable"}};
    for (int i = 0; i < 3; i++) {
        send_certificate(wrong[i].file);
        HEARD("\"error\":\"bad_cert\"");
        HEARD(wrong[i].why);
    }
    sim_flash_full = true;
    send_certificate("next");
    HEARD("\"error\":\"failed\"");
    sim_flash_full = false;
    CHECK(certificate_until() == 2087901296);

    /* Only in idle and fault, and not while a test over USB runs */
    command("manual_start\"");
    send_part("next", 1, 2, 0, 2048);
    HEARD("wrong_mode");
    command("stop\"");
    type("run long", 2);
    send_certificate("next");
    HEARD("\"error\":\"failed\"");
    type("stop", 1);

    /* The new one is used from the next connection, and the open link stays. */
    send_certificate("next");
    HEARD("\"result\":{\"cert_until\":2114380800}");
    HEARD("\"type\":\"state\"");
    HEARD("\"cert_until\":2114380800,\"time\"");
    CHECK(!heard("BEGIN") && !said("BEGIN") && sim_link_is_open());
    send_certificate("next"); /* the same end: the state comes again */
    HEARD("\"type\":\"state\"");
    CHECK(strcmp(sim_link_certificate(), old) == 0);
    CHECK(sim_link_open(NULL) && strcmp(sim_link_certificate(), new) == 0);
    HEARD("CLOSE 4001 replaced");
    sim_run(0.1);

    /* The parts are gone when the link closes. */
    send_part("mower", 1, 2, 0, 2048);
    sim_link_leave();
    CHECK(sim_link_open(NULL));
    send_part("mower", 2, 2, 2048, 2048);
    HEARD("bad_request");
    send_certificate("large");
    HEARD("\"cert_until\":2087901296");

    /* While another connection opens, also one that never finishes, the setpoints go on. */
    command("manual_start\"");
    steer(0.2, 0, 1);
    sim_clear();
    sim_handshake_s = 100;
    for (int i = 0; i < 3; i++) {
        CHECK(!sim_link_open(NULL));
        CHECK(sim_power(0) != 0);
        steer(0.2, 0, 0.3);
    }
    CHECK(!heard("drive_timeout") && !heard("CLOSE"));
    command("stop\"");
    sim_handshake_s = 0.5; /* too slow only while the first client is there */
    CHECK(!sim_link_open(NULL));
    sim_client_alive = false;
    sim_run(2);
    sim_client_alive = true;
    CHECK(sim_link_open(NULL));
    sim_handshake_s = 0;
    sim_run(0.1);

    /* Without enough memory, a connection or a test is refused. */
    sim_free_memory = 60000;
    CHECK(!sim_link_open(NULL));
    type("run spin", 1);
    SAID("FAIL: not enough memory");
    CHECK(all_off());
    sim_free_memory = 200000;
    CHECK(sim_link_is_open());
    sim_link_leave();
    free(old);
    free(new);
}

/* The blade holds its speed within 5 %. */
#define BLADE_AT(rpm) CHECK_NEAR(sim_shaft[2].speed * 60, rpm, 0.05 * (rpm))

static void blade_tests(void)
{
    steer(0.2, 0, 4); /* the blade stands still */
    command("blade\",\"on\":true,\"rpm\":1000");
    steer(0.2, 0, 0.1);
    CHECK(sim_power(2) > 0 && sim_power(2) < 14); /* no hard start: 100 % per second */
    steer(0.2, 0, 4);
    BLADE_AT(1000);
    command("blade\",\"on\":true,\"rpm\":2800");
    steer(0.2, 0, 4);
    BLADE_AT(2800);

    /* A lower speed, without a stop on the way. */
    command("blade\",\"on\":true,\"rpm\":2000");
    for (int i = 0; i < 40; i++) {
        steer(0.2, 0, 0.1);
        CHECK(sim_shaft[2].speed * 60 > 1700);
    }
    BLADE_AT(2000);
    command("blade\",\"on\":true,\"rpm\":5000");
    HEARD("bad_request");
    steer(0.2, 0, 1);
    BLADE_AT(2000);

    /* A load comes and goes. */
    const double power = sim_power(2);
    sim_shaft[2].load = 8;
    steer(0.2, 0, 3);
    BLADE_AT(2000);
    CHECK(sim_power(2) > power + 10);
    sim_shaft[2].load = 0;
    steer(0.2, 0, 3);
    BLADE_AT(2000);

    /* Too much load: full power, as fast as it can, and no fault. Then back without a jump far above the speed. */
    sim_shaft[2].load = 30;
    sim_clear();
    steer(0.2, 0, 5);
    CHECK(sim_power(2) == 100);
    CHECK_NEAR(sim_shaft[2].speed, 25, 1);
    CHECK(!heard("fault"));
    sim_shaft[2].load = 0;
    for (int i = 0; i < 40; i++) {
        steer(0.2, 0, 0.1);
        CHECK(sim_shaft[2].speed * 60 < 2500);
    }
    BLADE_AT(2000);

    /* At 0 it is switched on and stands still. */
    command("blade\",\"on\":true,\"rpm\":0");
    steer(0.2, 0, 4);
    CHECK(sim_power(2) == 0 && sim_shaft[2].speed < 1);
    sim_clear();
    steer(0.2, 0, 0.5);
    HEARD("\"blade.on\":true");
    command("blade\",\"on\":false,\"rpm\":\"x\"");
    HEARD("\"ok\":true");
    steer(0.2, 0, 0.5);
    HEARD("\"blade.on\":false");

    /* A blade that does not turn is a fault. */
    sim_shaft[2].blocked = true;
    command("blade\",\"on\":true,\"rpm\":1000");
    steer(0.2, 0, 2);
    HEARD("blade_stall");
    CHECK(all_off());
    sim_shaft[2].blocked = false;
    command("clear_fault\"");
    command("manual_start\"");
    steer(0.2, 0, 0.5);
}

static void link_tests(void)
{
    /* Only the page of the app and programs that are not browsers get in. */
    CHECK(!sim_link_open("https://example.com") && !sim_link_open("http://192.168.4.1") && !sim_link_open("https://app.rmx.lt.example.com"));
    sim_clear();
    CHECK(sim_link_open("https://app.rmx.lt"));
    sim_run(0.3);
    HEARD("\"type\":\"state\",\"data\":{\"protocol\":\"0.7\",\"boot\":1,");
    HEARD("\"partition\":\"ota_0\",\"mode\":\"idle\",\"control\":null");
    HEARD("\"speed_limit\":{\"max\":1,\"transit\":0.8,\"edge\":0.3,\"fill\":0.5,\"manual\":0.8}");
    HEARD("\"type\":\"telemetry\"");
    HEARD("\"battery.v\":12.7");

    /* Text that is not a message changes nothing. */
    const char *const junk[] = {"", "{", "[]", "{\"type\":5,\"data\":{}}", "{\"type\":\"cmd\"}", "{\"type\":\"drive\",\"data\":{\"seq\":1}}",
                                "[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[[["};
    for (size_t i = 0; i < sizeof junk / sizeof *junk; i++) sim_link_send(junk[i]);
    CHECK(sim_link_is_open() && all_off());

    sim_clear();
    sim_link_send("{\"type\":\"cmd\",\"data\":{\"cmd\":\"stop\"}}");
    sim_run(0.03);
    HEARD("\"id\":\"\"");
    HEARD("bad_request");
    command("dance\"");
    HEARD("unknown_cmd");
    command("dance\",\"note\":\"\\\"{{{{{{{{{{{{{{{{{{{{{{\""); /* deep only inside a text */
    HEARD("unknown_cmd");
    const char *const no_blade[] = {"blade\"", "blade\",\"rpm\":1000", "blade\",\"on\":true", "blade\",\"on\":true,\"rpm\":\"1000\"",
                                    "blade\",\"on\":true,\"rpm\":-1", "blade\",\"on\":true,\"rpm\":3000.5", "blade\",\"on\":1,\"rpm\":1000"};
    for (size_t i = 0; i < sizeof no_blade / sizeof *no_blade; i++) {
        command(no_blade[i]);
        HEARD("bad_request");
    }
    command("blade\",\"on\":true,\"rpm\":2400");
    HEARD("wrong_mode");
    command("stop\",\"expires_at\":1");
    HEARD("\"error\":\"expired\"");
    command("stop\",\"expires_at\":9999999999");
    HEARD("\"ok\":true");
    command("stop\",\"expires_at\":\"now\"");
    HEARD("bad_request");
    sim_run(0.3);
    HEARD("\"signal.rssi\":-71}}}");

    command("network\"");
    HEARD("\"result\":{\"lte\":{\"up\":true,\"seconds\":");
    HEARD(",\"rssi\":-71,\"error\":null},\"server\":{\"up\":false,\"seconds\":");
    HEARD("\"error\":\"no login certificate\"},\"ntrip\":null,\"wifi\":{\"up\":true,\"clients\":0,\"link\":true}}");
    type("internet radio_off", 1);
    command("network\"");
    HEARD("\"lte\":{\"up\":false,\"seconds\":");
    HEARD(",\"rssi\":null,\"error\":\"the connection ended\"}");
    type("internet radio_on", 5);

    /* Drive: speed, direction, limit and telemetry. */
    steer(0.5, 0, 0.5);
    CHECK(all_off());
    command("manual_start\"");
    HEARD("\"ok\":true,\"state\":\"done\"");
    HEARD("\"mode\":\"manual\",\"control\":\"link\"");
    command("blade\",\"on\":true,\"rpm\":2400"); /* no setpoints yet */
    HEARD("\"error\":\"failed\"");
    steer(0.4, 0, 2.5);
    const double per_m = 66 / (3.14159 * 0.30);
    CHECK_NEAR(sim_shaft[0].speed, 0.4 * per_m, 1);
    CHECK_NEAR(sim_shaft[1].speed, 0.4 * per_m, 1);
    HEARD("\"drive.left.speed\":0.4");
    steer(0, 0.8, 2);
    CHECK(sim_shaft[0].speed < -5 && sim_shaft[1].speed > 5);
    steer(-9, 0, 3);
    CHECK_NEAR(sim_shaft[0].speed, -0.8 * per_m, 1.5);
    steer(0, 50, 3);
    CHECK_NEAR(sim_shaft[0].speed, -0.8 * per_m, 1.5);
    CHECK_NEAR(sim_shaft[1].speed, 0.8 * per_m, 1.5);

    /* The limit changes at once, and goes to the flash only after the motors stopped. */
    command("speed_limit\",\"limits\":{\"manual\":0.2,\"edge\":null}");
    HEARD("\"result\":{\"max\":1,\"transit\":0.8,\"edge\":0.3,\"fill\":0.5,\"manual\":0.2}");
    steer(-9, 0, 2);
    CHECK_NEAR(sim_shaft[0].speed, -0.2 * per_m, 1);
    CHECK(storage_settings_get(SETTING_LIMIT_MANUAL) == 0.8f);
    command("speed_limit\",\"limits\":{\"manual\":0.8,\"speed\":1}");
    HEARD("bad_request");

    /* Blade, and a command that arrives twice. */
    command("blade\",\"on\":true,\"rpm\":2400");
    HEARD("\"ok\":true");
    steer(0.2, 0, 2);
    CHECK(sim_shaft[2].speed > 35);
    HEARD("\"blade.on\":true");
    command("blade\",\"on\":false");
    steer(0.2, 0, 1.5);
    CHECK(sim_power(2) == 0);
    s_command -= 2;
    command("blade\",\"on\":true,\"rpm\":2400"); /* the same id as the first one: only its ack comes again */
    HEARD("\"ok\":true");
    steer(0.2, 0, 0.5);
    CHECK(sim_power(2) == 0);
    s_command++;

    blade_tests();

    /* USB shows the outputs only when a motor starts, stops or turns the other way. */
    type("outputs on", 0.05);
    SAID("outputs: left ");
    sim_clear();
    steer(0.2, 0, 0.5);
    CHECK(!said("outputs"));
    steer(-0.2, 0, 1);
    SAID("outputs: left -");
    type("outputs maybe", 0.1);
    SAID("not understood");
    sim_clear();
    steer(0.2, 0, 1);
    CHECK(!said("outputs"));

    /* USB cannot start a test or write the flash now, but it can stop. */
    type("run long", 0.1);
    SAID("driven over the link, or an update runs");
    type("set kp 1", 0.1);
    SAID("driven over the link, or an update runs");
    steer(0.2, 0, 0.5);
    type("stop", 0.05);
    CHECK(all_off());
    HEARD("\"mode\":\"idle\"");
    sim_run(0.1);
    CHECK(storage_settings_get(SETTING_LIMIT_MANUAL) == 0.2f);

    /* The setpoints stop: everything is off after 0.4 s, the mode stays, and the blade does not come back. */
    command("manual_start\"");
    steer(0.2, 0, 0.3);
    command("blade\",\"on\":true,\"rpm\":2400");
    steer(0.2, 0, 1.5);
    sim_clear();
    sim_run(0.25); /* the last setpoint is 0.1 s old */
    CHECK(sim_power(0) != 0 && sim_power(2) != 0);
    sim_run(0.1);
    CHECK(all_off());
    sim_run(1);
    HEARD("\"event\":\"drive_timeout\"");
    CHECK(!heard("\"type\":\"state\""));
    steer(0.2, 0, 1);
    CHECK(sim_power(0) != 0 && sim_power(2) == 0);

    /* The Wi-Fi is cut: first the same stop, then the link closes and the mower is idle. */
    command("blade\",\"on\":true,\"rpm\":2400");
    steer(0.2, 0, 1);
    sim_client_alive = false;
    sim_run(0.45);
    CHECK(all_off());
    CHECK(sim_link_is_open());
    sim_run(5);
    CHECK(!sim_link_is_open() && all_off());
    CHECK(sim_kept_connections == 0);
    sim_client_alive = true;
    sim_clear();
    CHECK(sim_link_open(NULL));
    sim_run(0.03);
    HEARD("\"mode\":\"idle\"");

    /* A send that blocks closes the link too, also while the requests for the server wait. */
    command("manual_start\"");
    steer(0.2, 0, 1);
    sim_send_blocks = true;
    sim_run(3);
    CHECK(!sim_link_is_open() && all_off());
    CHECK(sim_kept_connections == 0);
    sim_send_blocks = false;
    CHECK(sim_link_open(NULL));

    /* A new client closes the older one, and the mower stops. */
    command("manual_start\"");
    steer(0.2, 0, 1);
    sim_clear();
    CHECK(sim_link_open(NULL));
    HEARD("CLOSE 4001 replaced");
    sim_run(0.03);
    CHECK(all_off());
    command("manual_start\"");
    HEARD("\"ok\":true");
    steer(0.2, 0, 0.5);
    sim_link_leave();
    sim_run(0.03);
    CHECK(all_off());
    CHECK(sim_link_open(NULL));

    /* A stall is a fault until it is cleared. */
    command("manual_start\"");
    sim_shaft[1].blocked = true;
    steer(0.2, 0, 3);
    HEARD("\"event\":\"fault\",\"code\":\"motor_stall\"");
    HEARD("\"mode\":\"fault\"");
    CHECK(all_off());
    sim_shaft[1].blocked = false;
    command("manual_start\"");
    HEARD("wrong_mode");
    command("clear_fault\"");
    HEARD("fault_cleared");

    /* The motor side is gone: the fault cannot be cleared before it answers again. */
    sim_run(1);
    command("manual_start\"");
    steer(0.2, 0, 1);
    sim_bus_broken = true;
    steer(0.2, 0, 1.2);
    HEARD("\"code\":\"internal\"");
    command("clear_fault\"");
    HEARD("\"error\":\"internal\"");
    sim_bus_broken = false;
    sim_run(1);
    command("clear_fault\"");
    HEARD("\"ok\":true");

    /* A test over USB keeps the link from driving, but the link can stop it. */
    type("run long", 2);
    command("manual_start\"");
    HEARD("A test over USB runs");
    CHECK(sim_power(0) == 100);
    command("stop\"");
    sim_run(0.05);
    CHECK(all_off());
    sim_run(1);
    SAID("RESULT long: FAIL (stopped over the link)");
    command("manual_start\"");
    HEARD("\"ok\":true");
    command("manual_stop\"");
    HEARD("\"mode\":\"idle\"");
    command("speed_limit\",\"limits\":{\"manual\":null}");
    sim_run(0.1);
    CHECK(storage_settings_get(SETTING_LIMIT_MANUAL) == 0.8f);

    /* The log keeps the test task busy, so nobody drives meanwhile. */
    command("manual_start\"");
    type("log", 0.1);
    SAID("driven over the link, or an update runs");

    /* The button stops the mower while the link drives. */
    steer(0.2, 0, 1);
    sim_button = true;
    steer(0.2, 0, 0.2);
    CHECK(all_off());
    sim_button = false;
    sim_run(0.1);
    CHECK(!control_local_remote());

    /* A stop over the link ends the countdown of the button. */
    type("button spin", 1);
    sim_button = true;
    sim_run(1.5);
    sim_button = false;
    sim_run(2);
    command("manual_start\"");
    HEARD("A test over USB runs");
    command("stop\"");
    SAID("stopped over the link");
    command("manual_start\"");
    HEARD("\"ok\":true");
    command("stop\"");
    sim_run(6);
    CHECK(all_off());
    storage_edit_set(SETTING_BUTTON_SEQUENCE, storage_list_item(SETTING_BUTTON_SEQUENCE).initial);

    /* A limit waits until the motors have no power, whenever the stop comes. */
    for (int i = 0; i < 40; i++) {
        command("manual_start\"");
        steer(0.3, 0, 0.5);
        command(i % 2 ? "speed_limit\",\"limits\":{\"edge\":0.2}" : "speed_limit\",\"limits\":{\"edge\":null}");
        sim_run(i * 0.001);
        command("stop\"");
    }
    CHECK(sim_saves_while_moving == 0);

    /* A message that is too long closes the link. */
    static char large[5000];
    memset(large, ' ', sizeof large - 1);
    sim_link_send(large);
    CHECK(!sim_link_is_open());
}

static gnss_position_t position(double seconds)
{
    gnss_position_t p;
    sim_run(seconds);
    gnss_read(&p);
    return p;
}

static bool no_place(const gnss_position_t *p)
{
    return p->fix == GNSS_FIX_NONE && isnan(p->latitude) && isnan(p->longitude) && isnan(p->height) && isnan(p->accuracy) &&
           isnan(p->correction_age) && isnan(p->speed) && isnan(p->direction);
}

static bool nothing_known(const gnss_position_t *p) { return !p->answers && p->satellites == 0 && no_place(p); }

static void gnss_tests(void)
{
    CHECK(gnss_start_init(1, 1) == ESP_OK && gnss_init() == ESP_OK && sim_gnss_refused == 1); /* only the stray byte */
    gnss_position_t p = position(0.5);
    CHECK(p.fix == GNSS_FIX_SINGLE && p.satellites == 28);
    CHECK_NEAR(p.latitude, sim_gnss_latitude, 1e-9);
    CHECK_NEAR(p.longitude, sim_gnss_longitude, 1e-9);
    CHECK_NEAR(p.height, 60.2103, 1e-4);
    CHECK_NEAR(p.accuracy, 0.05, 1e-6);
    CHECK(p.speed == 0 && isnan(p.direction) && isnan(p.correction_age));
    type("status", 0.1);
    SAID("position: single, 28 satellites, accuracy 0.050 m, speed 0.00 m/s\n");
    CHECK(!said("12.345") && !said("45.678"));

    /* It drives, with corrections. Then it stands still, and the noise of the speed gives no direction. */
    sim_gnss_kind = "NARROW_INT";
    sim_gnss_speed = 0.4;
    sim_gnss_correction_age = 1.2;
    p = position(0.5);
    CHECK(p.fix == GNSS_FIX_RTK_FIXED);
    CHECK_NEAR(p.speed, 0.4, 1e-6);
    CHECK_NEAR(p.direction, 271.5, 1e-4);
    CHECK_NEAR(p.correction_age, 1.2, 1e-6);
    type("status", 0.1);
    SAID("position: rtk_fixed, 28 satellites, accuracy 0.050 m, speed 0.40 m/s, direction 271.5 degrees, corrections 1.2 s old");
    static const double tracks[] = {0, 90, 180, 359.9, 0.1}; /* a turn, also through north */
    for (size_t i = 0; i < sizeof tracks / sizeof *tracks; i++) {
        sim_gnss_track = tracks[i];
        CHECK_NEAR(position(0.5).direction, tracks[i], 1e-4);
    }
    /* Weak reception: a still antenna seems to move. */
    sim_gnss_speed_deviation = 0.2;
    CHECK(isnan(position(0.5).direction));
    sim_gnss_speed_deviation = 0.04;
    CHECK_NEAR(position(0.5).direction, 0.1, 1e-4);
    sim_gnss_speed_deviation = 0.001;
    sim_gnss_speed = 0.03;
    p = position(0.5);
    CHECK(p.fix == GNSS_FIX_RTK_FIXED && isnan(p.direction));
    CHECK_NEAR(p.speed, 0.03, 1e-6);

    /* Without the antenna */
    sim_gnss_kind = NULL;
    p = position(0.5);
    CHECK(p.answers && no_place(&p));
    type("status", 0.1);
    SAID("position: none, 28 satellites\n");
    sim_gnss_kind = "SINGLE";
    sim_gnss_speed = 0;
    CHECK(position(0.5).fix == GNSS_FIX_SINGLE);

    /* Damaged messages: the last position ends after 1 s, and it comes back. */
    sim_gnss_damaged = true;
    CHECK(position(0.8).fix == GNSS_FIX_SINGLE);
    p = position(0.5);
    CHECK(nothing_known(&p) && p.satellites == 0);
    sim_gnss_damaged = false;
    CHECK(position(0.5).fix == GNSS_FIX_SINGLE);

    /* The module is gone, and starts again without its commands. */
    sim_gnss_connected = false;
    sim_gnss_restart();
    p = position(1.3);
    CHECK(nothing_known(&p));
    type("status", 0.1);
    SAID("position: the GNSS module does not answer\n");
    sim_run(2);
    SAID("the module does not answer");
    sim_clear();
    sim_run(20);
    CHECK(!said("the module")); /* only once */
    sim_gnss_connected = true;
    CHECK(position(4).fix == GNSS_FIX_SINGLE);
    SAID("the module answers again");
    sim_gnss_start();
    CHECK(position(0.5).fix == GNSS_FIX_SINGLE);
    SAID("the module started again");
    CHECK(!said("12.345") && !said("45.678"));
}

/* A person at the USB port and the app over the link see the same, and the mower drives without the module. */
static void position_report_tests(void)
{
    sim_link_open(NULL);
    sim_gnss_kind = "NARROW_INT";
    sim_gnss_speed = 0.4;
    sim_gnss_track = 271.5;
    sim_gnss_correction_age = 1.2;
    sim_run(0.5);
    type("position", 0.5);
    SAID("latitude 12.34567891, longitude -45.67891234, height 60.210 m\nposition: rtk_fixed, 28 satellites, accuracy 0.050 m, "
         "speed 0.40 m/s, direction 271.5 degrees, corrections 1.2 s old\n");
    /* The wheels stand, so the front is not known yet. */
    HEARD("\"position.lat\":12.34567891,\"position.lon\":-45.67891234,\"position.heading\":null,\"position.alt\":60.210,"
          "\"position.speed\":0.40,\"gnss.fix\":4,\"gnss.sats\":28,\"gnss.accuracy\":0.187,\"gnss.correction_age\":1.2,");

    /* Backward: the front of the mower points the other way. */
    command("manual_start\"");
    steer(-0.3, 0, 8);
    sim_clear();
    steer(-0.3, 0, 0.5);
    HEARD("\"position.heading\":91.");

    sim_gnss_kind = NULL;
    steer(0.3, 0, 1);
    sim_clear();
    steer(0.3, 0, 0.5);
    HEARD("\"position.lat\":null,\"position.lon\":null,\"position.heading\":null,\"position.alt\":null,\"position.speed\":null,"
          "\"gnss.fix\":0,\"gnss.sats\":28,\"gnss.accuracy\":null,\"gnss.correction_age\":null,");
    sim_gnss_kind = "SINGLE";

    sim_gnss_connected = false;
    sim_gnss_restart();
    steer(0.3, 0, 1.5);
    sim_clear();
    steer(0.3, 0, 3);
    HEARD("\"position.lat\":null,");
    HEARD("\"gnss.fix\":null,\"gnss.sats\":null,");
    CHECK(!heard("\"gnss.fix\":0") && !heard("\"event\""));
    CHECK_NEAR(sim_shaft[0].speed, 0.3 * 66 / (3.14159 * 0.30), 1);
    command("stop\"");
    HEARD("\"ok\":true");
    type("position", 0.1);
    SAID("position: the GNSS module does not answer\n");
    sim_gnss_connected = true;
    sim_run(4);
    sim_clear();
    sim_run(0.5);
    HEARD("\"position.lat\":12.345678"); /* of the axle */
    CHECK(all_off());
}

static bool is_online(void)
{
    internet_status_t status;
    internet_read(&status);
    return status.online;
}

static void wait_online(int seconds)
{
    for (int i = 0; i < seconds * 10 && !is_online(); i++) sim_run(0.1);
    CHECK(is_online());
}

static void internet_tests(void)
{
    CHECK(internet_start_init(1, 1, 1, 1) == ESP_OK && internet_init() == ESP_OK && internet_pause_init() == ESP_OK);
    wait_online(30);
    CHECK(sim_sessions == 1 && internet_clock_init() == ESP_OK);
    SAID("the clock is set");
    type("status", 0.1);
    SAID("internet: online for ");
    SAID(" s, signal -71 dBm");
    SAID(" UTC");

    /* The signal is read each minute. */
    sim_signal = -97;
    sim_run(63);
    type("status", 0.1);
    SAID("signal -97 dBm");
    sim_signal = 0;
    sim_run(63);
    type("status", 0.1);
    CHECK(!said("dBm"));
    sim_signal = -71;

    /* The signal is lost and comes back: the same session connects again. */
    type("internet radio_off", 1);
    SAID("offline: the connection ended");
    type("status", 0.1);
    SAID("internet: offline for ");
    SAID(" s, the connection ended");
    CHECK(!said("dBm"));
    sim_run(60);
    type("internet radio_on", 0);
    wait_online(3);
    CHECK(sim_sessions == 1 && sim_dials == 2);

    /* No signal for longer: the modem restarts, and the radio stays off. Then the mower is online soon after the signal is back. */
    type("internet radio_off", 200);
    SAID("offline: no mobile network");
    CHECK(sim_sessions == 2 && !sim_radio_on);
    type("internet radio_on", 0);
    wait_online(3);
    CHECK(sim_sessions == 2);

    /* The connection looks open and carries no data. */
    sim_internet_dead = true;
    sim_run(64);
    SAID("offline: the connection carries no data");
    wait_online(3);
    CHECK(sim_sessions == 2);

    /* Connections fail for long: the waiting times grow, and there is no end. */
    sim_internet = false;
    sim_run(70);
    SAID("offline: no connection");
    const int before = sim_sessions;
    CHECK(before >= 5 && before <= 6);
    sim_run(140);
    CHECK(sim_sessions - before >= 1 && sim_sessions - before <= 2);
    sim_internet = true;
    wait_online(170);

    /* The modem goes off: a restart at once, not after a waiting time */
    type("internet modem_off", 6);
    SAID("offline: the modem is off");
    wait_online(10);

    /* The gateway board restarts: the connection stays. */
    const int dials = sim_dials;
    sim_gateway_restart();
    sim_run(70);
    CHECK(is_online() && sim_dials == dials);
    type("internet nonsense", 1);
    SAID("not understood");

    /* The connection is lost while the motors run: it dials again, and the modem does not restart until they stand. */
    int sessions = sim_sessions, steps = sim_radio_steps;
    type("duty 0 0 30 100", 1);
    sim_internet = false;
    sim_run(40);
    SAID("the repair waits until the motors stand");
    CHECK(sim_power(2) != 0 && sim_dials == dials + 1 && sim_sessions == sessions && sim_radio_steps == steps);
    internet_status_t status;
    internet_read(&status);
    CHECK(strcmp(status.error, "waits until the motors stand") == 0);
    sim_internet = true;
    type("stop", 1);
    CHECK(sim_power(2) == 0);

    /* The motors start again during the restart: the modem starts, and joins the network when they stand. */
    sim_run(5);
    CHECK(!sim_modem_on);
    steps = sim_radio_steps;
    type("duty 30 30 0 100", 20);
    CHECK(sim_power(0) != 0 && sim_modem_on && !sim_radio_on && sim_sessions == sessions + 1);
    CHECK(sim_radio_steps == steps && !is_online());
    type("stop", 0);
    wait_online(3);
    CHECK(sim_radio_on && sim_sessions == sessions + 1);

    /* A pause during a start of the modem waits until the modem answers. Then the modem stays free. */
    sim_internet = false;
    sim_run(1);
    sim_internet = true;
    internet_pause_begin();
    CHECK(!internet_pause_ready());
    for (int i = 0; i < 300 && !internet_pause_ready(); i++) sim_run(0.1);
    CHECK(internet_pause_ready() && sim_modem_on);
    sessions = sim_sessions;
    sim_run(30);
    CHECK(sim_sessions == sessions && !is_online());
    /* An end and a new begin at once: not ready with the modem in use */
    internet_pause_end();
    CHECK(!internet_pause_ready());
    wait_online(40);
}

/* ---- certificates by one-time code */

/* A person has the page open for this time. */
static void watch(double seconds)
{
    for (double t = 0; t < seconds; t += 5) {
        CHECK(sim_page(HTTP_GET, "/") == 200);
        sim_run(seconds - t < 5 ? seconds - t : 5);
    }
}

static bool shows(const char *text)
{
    CHECK(sim_page(HTTP_GET, "/") == 200);
    CHECK(!strstr(sim_page_text(), "PRIVATE") && !strstr(sim_page_text(), "CERTIFICATE"));
    CHECK(!sim_server_secret()[0] || !strstr(sim_page_text(), sim_server_secret()));
    return strstr(sim_page_text(), text);
}

#define SHOWS(text) do { if (!shows(text)) { fprintf(stderr, "%s\n", sim_page_text()); CHECK(shows(text)); } } while (0)

/* No secret is in the log. This ends each part, and the next one starts with an empty log. */
static void check_log(void)
{
    CHECK(!said("-----BEGIN") && !said("PRIVATE KEY") && !said("approve#"));
    CHECK(!sim_server_code()[0] || (!said(sim_server_code()) && !said(sim_server_secret())));
    sim_clear();
}

/* The page stays open until the mower asked for a new code. */
static void open_code(void)
{
    const int asks = sim_server_asks;
    for (int i = 0; i < 20 && (sim_server_asks == asks || !shows(sim_server_code())); i++) watch(1);
    CHECK(sim_server_asks == asks + 1);
    SHOWS(sim_server_code());
}

static void expect_login(const char *file, uint32_t until)
{
    char *now = certificate_text_read(), *wanted = read_certificate(file);
    CHECK(now && strcmp(now, wanted) == 0 && certificate_until() == until);
    free(now);
    free(wanted);
}

static void first_code_tests(void)
{
    /* The network is open without a certificate, and the page has only one address. */
    CHECK(strcmp(sim_page_network, "ap1") == 0 && !certificate_text_read() && certificate_until() == 0 && !sim_link_open(NULL));
    CHECK(sim_page(HTTP_POST, "/") == 405 && sim_page(HTTP_GET, "/link") == 404 && sim_page(HTTP_GET, "/index.html") == 404);
    SHOWS("Waiting for the internet");
    SHOWS("The mower has no internet");
    SHOWS("http-equiv=\"refresh\" content=\"5\"");
    sim_internet = false;
    sim_run(20);
    sim_internet = true;
    wait_online(170);
    sim_run(60);
    CHECK(sim_server_asks == 0); /* nobody has the page open */

    open_code();
    CHECK(sim_server_asks == 1);
    SHOWS("https://app.rmx.lt/approve#");
    SHOWS("5 more minutes");
    CHECK(!strstr(sim_page_text(), "refused"));

    /* The person leaves the page: the mower still asks every 5 s and the time of the answer. */
    const int collects = sim_server_collects;
    sim_run(60);
    CHECK(sim_server_collects - collects >= 8 && sim_server_collects - collects <= 12);
    sim_internet_dead = true;
    sim_run(70);
    SHOWS(sim_server_code());
    sim_internet = false;
    sim_run(1);
    SHOWS("The mower has no internet now");
    sim_internet = true;
    wait_online(170);
    CHECK(sim_server_asks == 1);

    /* The code ends. A new one comes only with an open page. */
    char old[10];
    strcpy(old, sim_server_code());
    sim_run(300);
    CHECK(sim_server_asks == 1);
    const int ended = sim_server_collects;
    sim_run(60);
    CHECK(sim_server_collects == ended);
    open_code();
    CHECK(!shows(old));
    watch(330);
    CHECK(sim_server_asks == 3 && shows(sim_server_code())); /* with an open page it comes by itself */
    check_log();
}

static void lost_answer_tests(void)
{
    wait_online(30);
    /* The answer with the code is lost: the person sees that, and then the next code. */
    int asks = sim_server_asks;
    sim_server_lost = 1;
    watch(17);
    SHOWS("The server does not answer");
    watch(10);
    CHECK(sim_server_asks == asks + 2);
    SHOWS(sim_server_code());

    /* Too many requests, with and without a time to wait */
    sim_server_status = 429;
    sim_server_retry_after = 100;
    sim_run(8);
    int collects = sim_server_collects;
    sim_run(90);
    CHECK(sim_server_collects == collects);
    sim_server_retry_after = 0;
    sim_server_status = 500;
    sim_run(12);
    CHECK(sim_server_collects > collects);
    sim_run(100);
    collects = sim_server_collects;
    sim_run(180);
    CHECK(sim_server_collects - collects >= 2 && sim_server_collects - collects <= 3); /* one each 60 s */
    sim_server_status = 302;
    sim_run(62);
    CHECK(shows(sim_server_code()));
    sim_server_status = 400;
    sim_run(62);
    sim_server_status = 0;
    SHOWS("Failed"); /* a second load is a new try */
    CHECK(strstr(sim_page_text(), "The server refused the request") && !strstr(sim_page_text(), "refresh"));

    /* Not enough memory for the encryption: the mower waits, and does not ask. */
    asks = sim_server_asks;
    sim_free_memory = 60000;
    watch(20);
    CHECK(sim_server_asks == asks);
    sim_free_memory = 200000;
    watch(30);
    CHECK(sim_server_asks == asks + 1);
    check_log();
}

/* The person approves, and the mower does not take what the server gives. */
static void refuse(const char *why)
{
    if (!shows(sim_server_code())) open_code();
    sim_server_name = sim_server_name ? sim_server_name : "mower-01";
    sim_run(9);
    if (!said(why)) fprintf(stderr, "%s", sim_output());
    CHECK(said(why));
    SHOWS("Failed");
    CHECK(strstr(sim_page_text(), why) && !strstr(sim_page_text(), "refresh"));
    const int asks = sim_server_asks;
    sim_run(30);
    CHECK(sim_server_asks == asks);
    sim_server_name = NULL;
    sim_server_link = "mower";
    sim_server_until = "20360101000000";
    sim_server_other_key = false;
    open_code(); /* the next load is a new try */
    check_log();
}

static void wrong_certificate_tests(void)
{
    sim_server_other_key = true;
    refuse("The key does not fit the certificate");
    sim_server_link = "mixed";
    refuse("The key does not fit the certificate");
    sim_server_link = "other";
    refuse("The certificate is for another name");
    sim_server_name = "mower-02";
    refuse("The certificate is for another name");
    sim_server_until = "20260102000000";
    refuse("A certificate ended");
    sim_server_link = "ended";
    refuse("A certificate ended");
    sim_flash_full = true;
    refuse("The certificates cannot be stored");
    sim_flash_full = false;
}

static void good_certificate_tests(void)
{
    /* The person approves while the mower drives: the certificates wait, because the flash stops the motors. */
    sim_type("duty 50 50 0 20");
    sim_run(1);
    sim_server_name = "mower-01";
    sim_server_lost = 1; /* and the first answer with them is lost */
    sim_run(16);
    CHECK(sim_power(0) == 50 && certificate_until() == 0);
    sim_run(30);
    expect_login("mower", 2087901296);
    CHECK(sim_saves_while_moving == 0);
    SHOWS("Done");
    SHOWS("This is mower-01.");
    CHECK(sim_link_open(NULL)); /* without a restart */
    sim_link_leave();
    const int asks = sim_server_asks, collects = sim_server_collects;
    watch(60);
    CHECK(sim_server_asks == asks && sim_server_collects == collects);
    char *login = storage_identity_get_login();
    CHECK(login && strstr(login, "BEGIN CERTIFICATE") && !strstr(login, "PRIVATE"));
    free(login);
    check_log();
}

/* The broker refuses the login of the mower this many times, and then not any more. */
static void refuse_login(int times)
{
    const int before = sim_broker_refusals;
    sim_broker_refuses = true;
    sim_broker_kick = sim_broker_has_mower();
    for (int i = 0; i < 4000 && sim_broker_refusals < before + times; i++) sim_run(0.1);
    CHECK(sim_broker_refusals == before + times);
    sim_broker_refuses = false;
}

static void wait_login(double seconds)
{
    for (double t = 0; t < seconds && !sim_broker_has_mower(); t += 0.1) sim_run(0.1);
    CHECK(sim_broker_has_mower());
}

static void refused_login_tests(void)
{
    const int asks = sim_server_asks;
    refuse_login(2);
    wait_login(20);
    refuse_login(2); /* two and two are not three in a row */
    SHOWS("Done");
    wait_login(100);
    SHOWS("Done");
    CHECK(sim_server_asks == asks);
    sim_server_name = NULL;
    refuse_login(3);
    sim_broker_refuses = true;
    SHOWS("The server refused the login certificate");
    open_code();
    SHOWS("The server refused the login certificate");
    expect_login("mower", 2087901296); /* it keeps them */
    CHECK(sim_link_open(NULL));
    sim_link_leave();
    sim_broker_refuses = false;
    wait_login(301); /* a login that works ends it, and the code is not used any more */
    SHOWS("Done");
    const int collects = sim_server_collects;
    sim_run(20);
    CHECK(sim_server_collects == collects);
    refuse_login(3);
    sim_broker_refuses = true;
    open_code();

    /* A wrong certificate leaves the old ones. */
    sim_server_link = "mixed";
    refuse("The key does not fit the certificate");
    expect_login("mower", 2087901296);

    /* The new ones replace both, also with another name. */
    sim_server_name = "mower-77";
    sim_server_link = "other";
    sim_server_until = "20350101000000";
    sim_run(10);
    expect_login("other", 2114380800);
    SHOWS("This is mower-77.");
    sim_broker_refuses = false; /* the mower logs in with the new one at once */
    wait_login(301);
    CHECK(strcmp(sim_broker_name(), "mower-77") == 0);
    check_log();
}

static void ended_certificate_tests(void)
{
    /* The clock is after the end of the login certificate, and before the end of the one of the link. */
    sim_clock_shift_s = 2051222400LL + 86400 * 30 - time(NULL); /* 2035-01-31 */
    sim_server_name = NULL;
    open_code();
    CHECK(!strstr(sim_page_text(), "refused"));
    sim_server_name = "mower-01";
    sim_server_link = "next";
    sim_server_until = "20450101000000";
    sim_run(10);
    expect_login("next", 2114380800);
    SHOWS("This is mower-01.");
    check_log();

    /* A certificate over the direct link leaves the login certificate. */
    CHECK(sim_link_open(NULL));
    sim_run(1);
    send_certificate("mower");
    HEARD("\"cert_until\":2087901296");
    sim_link_leave();
    SHOWS("Done");
}

static void enrollment_tests(void)
{
    wait_online(30);
    wrong_certificate_tests();
    good_certificate_tests();
    refused_login_tests();
    ended_certificate_tests();
    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
    CHECK(storage_caster_edit_set("caster.example", 2101, "MOUNT", "u", "p") == ESP_OK);
    sim_flash_file(CERTIFICATES "/flash.bin", true);
}

static bool reported(const char *text) { return strstr(sim_broker_state(), text) != NULL; }

static bool answered(const char *text) { return strstr(sim_broker_answers_text(), text) != NULL; }
#define ANSWERED(text) do { if (!answered(text)) { fprintf(stderr, "%s\n", sim_broker_answers_text()); CHECK(answered(text)); } } while (0)

/* As command(), but from the server. The waiting time of the mower for its answers is 0.1 s. */
static void order(const char *cmd)
{
    char text[4096];
    sim_broker_clear();
    snprintf(text, sizeof text, "{\"id\":\"s-%d\",\"cmd\":\"%s}", ++s_command, cmd);
    sim_broker_send(text, false);
    sim_run(0.25);
}

static int count_answers(void)
{
    int n = 0;
    for (const char *c = sim_broker_answers_text(); (c = strchr(c, '\n')); c++) n++;
    return n;
}

/* The mower gets its certificates and logs in, without a restart. */
static void log_in(void)
{
    open_code();
    sim_server_name = "mower-01";
    sim_run(10);
    wait_login(5);
    sim_run(0.5);
}

#define CASTER(host, port, mountpoint, user, password) "ntrip_set\",\"host\":\"" host "\",\"port\":" port ",\"mountpoint\":\"" mountpoint "\",\"user\":\"" user "\",\"password\":\"" password "\""

/* Nothing that leaves the mower holds the password. The values are invented. */
static bool leaked(const char *password)
{
    return said(password) || heard(password) || strstr(sim_broker_answers_text(), password) || reported(password);
}

static void ntrip_settings_tests(void)
{
    storage_caster_t c;
    char long_text[66] = {0};
    memset(long_text, 'x', 65);
    CHECK(storage_caster_init() == ESP_OK && storage_caster_edit_init() == ESP_OK && !storage_caster_get(&c));
    wait_online(30);
    log_in();
    order("ntrip_clear\"");
    ANSWERED("\"cmd\":\"ntrip_clear\",\"ok\":true"); /* nothing to forget */

    order(CASTER("caster.example", "2101", "MOUNT", "some user", "pass:word \\\"1"));
    ANSWERED("\"cmd\":\"ntrip_set\",\"ok\":true,\"state\":\"done\",\"time\"");
    CHECK(!leaked("pass:word"));
    CHECK(storage_caster_get(&c) && c.port == 2101 && strcmp(c.host, "caster.example") == 0 && strcmp(c.mountpoint, "MOUNT") == 0);
    CHECK(strcmp(c.user, "some user") == 0 && strcmp(c.password, "pass:word \"1") == 0);

    /* A wrong value changes nothing: one that is missing, too long or out of range, or that would add a line to the request. */
    char too_long[200];
    snprintf(too_long, sizeof too_long, "ntrip_set\",\"host\":\"h\",\"port\":1,\"mountpoint\":\"m\",\"user\":\"u\",\"password\":\"%s\"", long_text);
    const char *const wrong[] = {
        "ntrip_set\"", CASTER("", "2101", "m", "u", "secret-2"), CASTER("h", "0", "m", "u", "secret-2"), CASTER("h", "65536", "m", "u", "secret-2"),
        CASTER("h", "\"2101\"", "m", "u", "secret-2"), CASTER("h", "2.5", "m", "u", "secret-2"), CASTER("h", "2101", "", "u", "secret-2"),
        CASTER("h h", "2101", "m", "u", "secret-2"), CASTER("h", "2101", "m\\r\\nX: y", "u", "secret-2"), CASTER("h", "2101", "m", "u:v", "secret-2"),
        CASTER("h", "2101", "m", "u", "secret-2\\n"), "ntrip_set\",\"host\":\"h\",\"port\":2101,\"mountpoint\":\"m\",\"user\":\"secret-2\"", too_long};
    for (size_t i = 0; i < sizeof wrong / sizeof *wrong; i++) {
        order(wrong[i]);
        ANSWERED("\"error\":\"bad_request\"");
        CHECK(!leaked("secret-2") && !leaked("xxxxxxxx") && storage_caster_get(&c) && strcmp(c.host, "caster.example") == 0);
    }

    /* The flash is full, and then a motor runs. The server sends the settings again later. */
    sim_flash_full = true;
    order(CASTER("other.example", "2102", "M2", "", "secret-3"));
    ANSWERED("\"error\":\"failed\"");
    sim_flash_full = false;
    CHECK(!leaked("secret-3") && storage_caster_get(&c) && c.port == 2101);
    CHECK(sim_link_open(NULL));
    command(CASTER("other.example", "2102", "M2", "", "secret-3")); /* only the server can do this */
    HEARD("unknown_cmd");
    command("manual_start\"");
    steer(0.2, 0, 1);
    order(CASTER("other.example", "2102", "M2", "", "secret-3"));
    ANSWERED("the motors are not off yet");
    CHECK(!leaked("secret-3") && storage_caster_get(&c) && c.port == 2101 && sim_saves_while_moving == 0);
    steer(0, 0, 3);
    command("manual_stop\"");
    sim_run(2);
    order(CASTER("other.example", "2102", "M2", "", "secret-3"));
    ANSWERED("\"ok\":true");
    CHECK(!leaked("secret-3") && storage_caster_get(&c) && c.port == 2102 && !c.user[0]);
    type("status", 1);
    SAID("corrections: on for ");
    CHECK(!leaked("secret-3") && !said("other.example"));

    /* The same settings again do not write to the flash. */
    sim_flash_full = true;
    order(CASTER("other.example", "2102", "M2", "", "secret-3"));
    ANSWERED("\"ok\":true");
    sim_flash_full = false;

    order("ntrip_clear\"");
    ANSWERED("\"ok\":true");
    CHECK(!storage_caster_get(&c));
    CHECK(storage_caster_edit_set(long_text, 1, "m", "", "") == ESP_ERR_INVALID_ARG && !storage_caster_get(&c));
    CHECK(sim_mutex_errors == 0);
}

static const char *value(const char *name);

/* The place of the simulated mower and the login are in no text. */
static void check_secrets(void)
{
    static const char *const secret[] = {"pass:word", "pass-two", "some user", "caster.example", "c29tZSB1c2Vy", "1220.74", "4540.73", "12.3456", "45.6789"};
    for (size_t i = 0; i < sizeof secret / sizeof *secret; i++) CHECK(!said(secret[i]) && !strstr(sim_broker_answers_text(), secret[i]) && !reported(secret[i]));
}

static corrections_status_t corrections(void)
{
    corrections_status_t now;
    corrections_read(&now);
    return now;
}

/* Returns the seconds until corrections arrive. */
static double wait_corrections(double seconds)
{
    double waited = 0;
    for (; waited < seconds && !corrections().up; waited += 0.1) sim_run(0.1);
    if (!corrections().up) fprintf(stderr, "%s\n", sim_output());
    CHECK(corrections().up);
    return waited;
}

/* The module got each correction that the server sent, in the same order, and nothing else. */
static void check_corrections(int least)
{
    if (sim_gnss_corrections != sim_caster_corrections) fprintf(stderr, "%d of %d corrections\n", sim_gnss_corrections, sim_caster_corrections);
    CHECK(sim_gnss_corrections >= least && sim_gnss_corrections == sim_caster_corrections && sim_gnss_sum == sim_caster_sum);
    CHECK(sim_gnss_broken_corrections == 0 && sim_gnss_refused == 1); /* the stray byte at the start */
}

#define FIRST_LOGIN CASTER("caster.example", "2101", "MOUNT", "some user", "pass:word \\\"1")
#define FIRST_LOGIN_BASE64 "c29tZSB1c2VyOnBhc3M6d29yZCAiMQ=="
#define SECOND_LOGIN CASTER("caster.example", "2101", "MOUNT", "some user", "pass-two")
#define SECOND_LOGIN_BASE64 "c29tZSB1c2VyOnBhc3MtdHdv"

static void corrections_tests(void)
{
    sim_caster_login = FIRST_LOGIN_BASE64;
    wait_online(30);
    log_in();
    type("status", 0.1);
    SAID("corrections: no login of an NTRIP server\n");

    /* No connection before the first position */
    order(FIRST_LOGIN);
    ANSWERED("\"ok\":true");
    sim_run(60);
    type("status", 0.1);
    SAID(", the GNSS module has no position yet\n");
    CHECK(sim_caster_tries == 0);
    sim_gnss_kind = "SINGLE";
    wait_corrections(5);
    CHECK(sim_caster_tries == 1 && corrections().known && !corrections().error);
    CHECK(strstr(sim_caster_heard, "GET /MOUNT HTTP/1.0\r\nHost: caster.example:2101\r\n") == sim_caster_heard);
    CHECK(strstr(sim_caster_heard, "\r\n\r\n$GNGGA,120000.00,1220.7407") && sim_caster_places == 1);

    /* A position each 10 s, and each correction whole. */
    sim_run(60);
    CHECK(sim_caster_places == 7 && sim_caster_tries == 1);
    check_corrections(120);
    type("status", 0.1);
    SAID("corrections: on for 6");
    order("network\"");
    ANSWERED("\"ntrip\":{\"up\":true,\"seconds\":6");
    CHECK(corrections().sent == sim_caster_received && corrections().received == sim_caster_sent);
    sim_run(61);
    CHECK(atoi(value("usage.ntrip.up")) > 500 && atoi(value("usage.ntrip.down")) > 50000);
    check_secrets();

    /* The module forgets its commands again and again. They come between two corrections. */
    for (int i = 0; i < 20; i++) {
        sim_gnss_restart();
        sim_gnss_sum = sim_caster_sum; /* the corrections go on, but a part of one can be lost in the restart */
        sim_gnss_corrections = sim_caster_corrections;
        gnss_position_t p;
        sim_run(1.5 + i * 0.013);
        gnss_read(&p);
        CHECK(!p.answers);
        sim_run(2.5);
        gnss_read(&p);
        CHECK(p.answers && sim_gnss_refused == 1);
    }
    CHECK(sim_caster_tries == 1);

    /* When the module says that it started, the position is back within 1 s. */
    for (int i = 0; i < 20; i++) {
        gnss_position_t p;
        sim_gnss_start();
        sim_gnss_sum = sim_caster_sum;
        sim_gnss_corrections = sim_caster_corrections;
        sim_run(0.5 + i * 0.013);
        gnss_read(&p);
        const unsigned reading = p.reading;
        sim_run(0.3);
        gnss_read(&p);
        CHECK(p.answers && p.reading >= reading + 2 && sim_gnss_refused == 1);
        sim_run(1);
    }
    CHECK(sim_caster_tries == 1);

    /* The person who drives does not feel the corrections. */
    CHECK(sim_link_open(NULL));
    command("manual_start\"");
    sim_clear();
    steer(0.3, 0, 30);
    CHECK(!heard("drive_timeout") && sim_shaft[0].speed > 1 && sim_caster_tries == 1);
    steer(0, 0, 3);
    command("manual_stop\"");
    sim_run(2);

    /* The same login again changes nothing. */
    order(FIRST_LOGIN);
    ANSWERED("\"ok\":true");
    sim_run(5);
    CHECK(sim_caster_tries == 1 && corrections().up);

    /* No mobile network for one minute, and then a line that is dead without an end */
    sim_internet = false;
    sim_run(60);
    CHECK(!corrections().up && sim_caster_tries == 1);
    type("status", 0.1);
    SAID(", no internet\n");
    sim_internet = true;
    wait_online(120);
    CHECK(wait_corrections(5) < 5 && sim_caster_tries == 2);
    sim_run(121);
    sim_caster = SIM_CASTER_QUIET;
    sim_run(35);
    CHECK(!corrections().up && strcmp(corrections().error, "the NTRIP server sends no corrections") == 0);
    sim_caster = SIM_CASTER_STREAMS;
    CHECK(wait_corrections(15) < 12);
    check_secrets();

    /* Another login is used at once, and without a login the connection ends. */
    const int tries = sim_caster_tries;
    sim_caster_login = SECOND_LOGIN_BASE64;
    order(SECOND_LOGIN);
    ANSWERED("\"ok\":true");
    sim_run(1.5);
    CHECK(sim_caster_tries == tries + 1 && strstr(sim_caster_heard, SECOND_LOGIN_BASE64));
    wait_corrections(5);
    order("ntrip_clear\"");
    sim_run(1);
    CHECK(!sim_caster_open && !corrections().up && !corrections().known);
    order("network\"");
    ANSWERED("\"ntrip\":null");
    sim_run(60);
    CHECK(sim_caster_tries == tries + 1);
    check_secrets();
    CHECK(sim_mutex_errors == 0);
}

/* The time from the end of try n to the next one. */
static double pause_after(int n) { return sim_caster_try_s[n + 1] - sim_caster_try_s[n]; }

/* An NTRIP server can block a mower that connects too often. */
static void corrections_pause_tests(void)
{
    wait_online(30);
    log_in();
    sim_caster_login = SECOND_LOGIN_BASE64;

    /* A wrong login: one try in 10 minutes. The right one is used at once. */
    order(FIRST_LOGIN);
    sim_run(5);
    CHECK(sim_caster_tries == 1 && strcmp(corrections().error, "the NTRIP server refused the login") == 0);
    order("network\"");
    ANSWERED("\"ntrip\":{\"up\":false");
    ANSWERED("\"error\":\"the NTRIP server refused the login\"");
    type("status", 0.1);
    SAID(", the NTRIP server refused the login\n");
    check_secrets();
    order(FIRST_LOGIN); /* the same one is not a new one */
    sim_run(585);
    CHECK(sim_caster_tries == 1);
    sim_run(20);
    CHECK(sim_caster_tries == 2);
    sim_internet = false; /* a lost line does not make the pause shorter */
    sim_run(30);
    sim_internet = true;
    sim_run(60);
    CHECK(sim_caster_tries == 2);
    order(SECOND_LOGIN);
    wait_corrections(4);
    CHECK(sim_caster_tries == 3);

    /* Each kind of trouble has growing pauses. Short connections do not make them short again. */
    static const struct { sim_caster_does_t does; const char *error; double takes; } trouble[] = {
        {SIM_CASTER_GONE, "the NTRIP server does not answer", 10}, {SIM_CASTER_NO_ANSWER, "the NTRIP server does not answer", 15},
        {SIM_CASTER_CLOSES, "the NTRIP server does not answer", 0}, {SIM_CASTER_BUSY, "the NTRIP server gave an unknown answer", 0},
        {SIM_CASTER_QUIET, "the NTRIP server sends no corrections", 30}};
    for (size_t i = 0; i < sizeof trouble / sizeof *trouble; i++) {
        order("ntrip_clear\"");
        sim_run(1);
        sim_caster = trouble[i].does;
        const int first = sim_caster_tries;
        order(SECOND_LOGIN);
        sim_run(10 + 20 + 3 * trouble[i].takes + 5);
        CHECK(sim_caster_tries == first + 3 && strcmp(corrections().error, trouble[i].error) == 0);
        for (int n = 0; n < 2; n++) CHECK_NEAR(pause_after(first + n), (10 << n) + trouble[i].takes, 1.5);
    }
    sim_caster = SIM_CASTER_NO_MOUNTPOINT;
    order("ntrip_clear\"");
    const int tries = sim_caster_tries;
    order(SECOND_LOGIN);
    sim_run(60);
    CHECK(sim_caster_tries == tries + 1 && strcmp(corrections().error, "the NTRIP server does not know the mount point") == 0);
    check_secrets();
}

static void server_command_tests(void)
{
    wait_online(30);
    log_in();
    order("stop\"");
    ANSWERED("\"cmd\":\"stop\",\"ok\":true,\"state\":\"done\",\"time\":1");
    order("dance\"");
    ANSWERED("\"error\":\"unknown_cmd\"");
    order("job_start\",\"version\":\"1.2.3\"");
    ANSWERED("\"error\":\"unknown_cmd\"");
    order("network\"");
    ANSWERED("\"lte\":{\"up\":true");

    /* The order of the errors: a command that belongs to the other connection is not known, whatever its parameters are. */
    order("cert\"");
    ANSWERED("\"error\":\"unknown_cmd\"");
    order("speed_limit\",\"expires_at\":1,\"limits\":{\"manual\":1001}");
    ANSWERED("\"error\":\"bad_request\"");
    order("manual_stop\",\"expires_at\":1");
    ANSWERED("\"error\":\"expired\"");
    order("manual_stop\"");
    ANSWERED("\"error\":\"wrong_mode\"");

    /* Not a command, one that is too long, one that is too deep, and the longest good one. */
    const char *const junk[] = {"hello", "[]", "{\"cmd\":\"stop\"}", "{\"id\":\"a b\",\"cmd\":\"stop\"}",
                                "{\"id\":\"d\",\"cmd\":\"stop\",\"x\":[[[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]]]}"};
    for (size_t i = 0; i < sizeof junk / sizeof *junk; i++) {
        sim_broker_clear();
        sim_broker_send(junk[i], false);
        sim_run(0.25);
        ANSWERED("{\"id\":\"\",");
        ANSWERED("bad_request");
        CHECK(count_answers() == 1);
    }
    static char text[6000];
    for (int size = 4096; size <= 5000; size += 904) {
        const int start = sprintf(text, "{\"id\":\"long-%d\",\"cmd\":\"stop\",\"note\":\"", size);
        memset(text + start, 'x', size - start - 2);
        strcpy(text + size - 2, "\"}");
        sim_broker_clear();
        sim_broker_send(text, false);
        sim_run(0.25);
        ANSWERED(size == 4096 ? "\"id\":\"long-4096\",\"cmd\":\"stop\",\"ok\":true" : "bad_request");
        CHECK(count_answers() == 1);
    }

    /* A command that the broker kept does not run. */
    sim_broker_clear();
    sim_broker_send("{\"id\":\"kept\",\"cmd\":\"speed_limit\",\"limits\":{\"edge\":0.1}}", true);
    sim_run(0.25);
    CHECK(count_answers() == 0 && !reported("\"edge\":0.1"));

    /* The answer is lost. The server repeats the command, and it does not run again: the phone changed the limit in between. */
    sim_broker_lost_answers = 1;
    order("speed_limit\",\"limits\":{\"edge\":0.2}");
    CHECK(count_answers() == 0 && reported("\"edge\":0.2"));
    CHECK(sim_link_open(NULL));
    command("speed_limit\",\"limits\":{\"edge\":0.3}");
    s_command -= 2;
    order("speed_limit\",\"limits\":{\"edge\":0.2}");
    ANSWERED("\"ok\":true,\"state\":\"done\",\"result\":{\"max\":1,\"transit\":0.8,\"edge\":0.2");
    CHECK(count_answers() == 1 && reported("\"edge\":0.3"));

    /* The same id from the other side is another command, and each side gets only its own answers. */
    sim_broker_clear();
    char same[64];
    snprintf(same, sizeof same, "{\"type\":\"cmd\",\"data\":{\"id\":\"s-%d\",\"cmd\":\"stop\"}}", s_command);
    s_command++;
    sim_clear();
    sim_link_send(same);
    sim_run(0.25);
    HEARD("\"cmd\":\"stop\",\"ok\":true");
    CHECK(count_answers() == 0);

    /* The phone drives. The server can only stop the mower, and that takes no longer than a stop of the phone. */
    command("manual_start\"");
    steer(0.2, 0, 1);
    order("manual_stop\"");
    ANSWERED("not_in_control");
    order("manual_start\""); /* also in the wrong mode */
    ANSWERED("not_in_control");
    steer(0.2, 0, 1);
    CHECK(sim_shaft[0].speed > 1);
    sim_broker_clear();
    sim_broker_send("{\"id\":\"now\",\"cmd\":\"stop\"}", false);
    sim_run(0.05);
    CHECK(all_off());
    sim_run(0.2);
    ANSWERED("\"id\":\"now\",\"cmd\":\"stop\",\"ok\":true");
    CHECK(reported("\"mode\":\"idle\",\"control\":null"));

    /* The mower counts the server as lost, but its line works: only a stop gets through. */
    sim_broker_server = false;
    sim_run(11);
    command("manual_start\"");
    steer(0.2, 0, 0.5);
    order("speed_limit\",\"limits\":{\"edge\":0.2}");
    CHECK(count_answers() == 0 && !heard("\"edge\":0.2"));
    order("stop\"");
    CHECK(all_off() && count_answers() == 0);
    sim_broker_server = true;
    sim_run(0.3);
    s_command--;
    order("stop\"");
    ANSWERED("\"ok\":true");
    CHECK(count_answers() == 1);
    CHECK(sim_mutex_errors == 0);
}

/* The last answer without its id and what changes with the time, as text to free */
static char *read_answer(const char *text)
{
    const char *last = NULL;
    for (const char *c = text; (c = strstr(c, "{\"id\":")); c++) last = c;
    CHECK(last);
    cJSON *ack = cJSON_Parse(last);
    CHECK(ack);
    cJSON_DeleteItemFromObject(ack, "id");
    cJSON_DeleteItemFromObject(ack, "time");
    cJSON *result = cJSON_GetObjectItem(ack, "result");
    cJSON_DeleteItemFromObject(cJSON_GetObjectItem(result, "lte"), "seconds");
    cJSON_DeleteItemFromObject(cJSON_GetObjectItem(result, "server"), "seconds");
    cJSON_DeleteItemFromObject(result, "uptime");
    char *plain = cJSON_PrintUnformatted(ack);
    cJSON_Delete(ack);
    return plain;
}

/* age: of the setpoint, by the clock of the server */
static void server_setpoint(int seq, double v, double age)
{
    char text[128];
    double now;
    CHECK(internet_clock_read(&now));
    snprintf(text, sizeof text, "{\"seq\":%d,\"time\":%.3f,\"v\":%g,\"w\":0}", seq, now - age, v);
    sim_broker_drive(text);
}

static void steer_from(control_side_t side)
{
    static int seq;
    char text[64];
    snprintf(text, sizeof text, "{\"seq\":%d,\"v\":0.2,\"w\":0}", ++seq);
    if (side == CONTROL_SERVER) server_setpoint(seq, 0.2, 0);
    else control_receive_message(side, "drive", text);
    sim_run(0.05);
}

/* Setpoints ten times per second, from both sides if they are not 0 */
static void steer_both(double from_link, double from_server, double seconds)
{
    static int seq = 1000;
    for (int i = 0; i < seconds * 10; i++) {
        char text[96];
        snprintf(text, sizeof text, "{\"type\":\"drive\",\"data\":{\"seq\":%d,\"v\":%g,\"w\":0}}", ++seq, from_link);
        if (from_server) server_setpoint(seq, from_server, 0.1);
        if (from_link) sim_link_send(text);
        sim_run(0.1);
    }
}

static void ignore(const char *type, const char *json) {}

static void server_drive_tests(void)
{
    /* Without a clock, the age of a setpoint is not known. The real server cannot reach the mower then. */
    double now;
    CHECK(!internet_clock_read(&now));
    control_open(CONTROL_SERVER, ignore, NULL);
    control_receive_message(CONTROL_SERVER, "cmd", "{\"id\":\"early\",\"cmd\":\"manual_start\"}");
    for (int i = 0; i < 5; i++) {
        char text[96];
        snprintf(text, sizeof text, "{\"seq\":%d,\"time\":%lld,\"v\":0.2,\"w\":0}", i, (long long)time(NULL));
        control_receive_message(CONTROL_SERVER, "drive", text);
        sim_run(0.1);
        CHECK(all_off());
    }
    control_receive_message(CONTROL_SERVER, "cmd", "{\"id\":\"early-2\",\"cmd\":\"stop\"}");
    control_close(CONTROL_SERVER);
    wait_online(30);
    log_in();
    CHECK(sim_link_open(NULL));

    /* Through the server, with the blade. The setpoints stop: so do the motors, and the mode stays. */
    order("manual_start\"");
    CHECK(reported("\"mode\":\"manual\",\"control\":\"server\""));
    steer_both(0, 0.2, 1);
    order("blade\",\"on\":true,\"rpm\":2000");
    ANSWERED("\"state\":\"done\"");
    steer_both(0, 0.2, 1);
    CHECK(sim_shaft[0].speed > 1 && sim_power(2) != 0);
    sim_run(0.25); /* the last setpoint is 0.1 s old */
    CHECK(!all_off());
    sim_run(0.1);
    CHECK(all_off() && reported("\"mode\":\"manual\""));

    /* Old, repeated, from the future, without a time: none of them counts. */
    static const char *const no_time[] = {"{\"seq\":5001,\"v\":0.2,\"w\":0}", "{\"seq\":5002,\"time\":null,\"v\":0.2,\"w\":0}",
                                          "{\"seq\":5003,\"time\":\"now\",\"v\":0.2,\"w\":0}", "{\"seq\":5004,\"time\":0,\"v\":0.2,\"w\":0}", "{", ""};
    for (size_t i = 0; i < sizeof no_time / sizeof *no_time; i++) sim_broker_drive(no_time[i]);
    server_setpoint(5010, 0.2, 1.1);
    server_setpoint(5011, 0.2, -1.2);
    sim_run(0.2);
    CHECK(all_off());
    server_setpoint(100, 0.2, 0.8);
    sim_run(0.1);
    CHECK(!all_off());
    for (int i = 0; i < 3; i++) {
        server_setpoint(100 - i, 0.2, 0);
        sim_run(0.1);
    }
    sim_run(0.1);
    CHECK(all_off());

    /* The phone cannot drive now, but it can stop. The setpoints that still come do nothing. */
    steer_both(-0.2, 0.2, 1);
    CHECK(sim_shaft[0].speed > 1);
    command("stop\"");
    steer_both(0, 0.2, 0.5);
    CHECK(all_off() && reported("\"mode\":\"idle\""));

    /* The phone drives, and the server can only stop it. */
    command("manual_start\"");
    steer_both(0.2, -0.2, 1);
    CHECK(sim_shaft[0].speed > 1);
    order("manual_start\"");
    ANSWERED("not_in_control");
    order("stop\"");
    steer_both(0.2, 0, 0.5);
    CHECK(all_off() && reported("\"mode\":\"idle\""));

    /* Both start at the same moment: the first one gets it, and the setpoints of the other one do nothing. */
    for (int first = CONTROL_SERVER; first <= CONTROL_LINK; first++) {
        const control_side_t second = first == CONTROL_SERVER ? CONTROL_LINK : CONTROL_SERVER;
        char id[64];
        snprintf(id, sizeof id, "{\"id\":\"both-%d\",\"cmd\":\"manual_start\"}", first);
        sim_clear();
        sim_broker_clear();
        control_receive_message(first, "cmd", id);
        control_receive_message(second, "cmd", id);
        sim_run(0.25);
        CHECK(!!strstr(sim_broker_answers_text(), "not_in_control") == (first == CONTROL_LINK));
        CHECK(!!heard("not_in_control") == (first == CONTROL_SERVER));
        steer_both(first == CONTROL_LINK ? 0.2 : -0.2, first == CONTROL_SERVER ? 0.2 : -0.2, 1);
        CHECK(sim_shaft[0].speed > 1);
        command("stop\"");
        steer_both(0.2, 0.2, 1);
        CHECK(all_off());
    }

    /* The line to the server ends during a drive through it: the mower stops and stays in manual. The phone can stop it and drive. */
    order("manual_start\"");
    steer_both(0, 0.2, 1);
    order("blade\",\"on\":true,\"rpm\":2000");
    steer_both(0, 0.2, 0.5);
    sim_clear();
    sim_broker_answers = false;
    sim_run(0.45);
    CHECK(all_off());
    sim_run(40);
    SAID("lost");
    HEARD("\"event\":\"drive_timeout\"");
    CHECK(!heard("\"mode\":\"idle\""));
    command("manual_start\"");
    HEARD("not_in_control");
    command("stop\"");
    HEARD("\"mode\":\"idle\"");

    /* The phone drives while the server comes back and is lost again. Nothing changes for it. */
    command("manual_start\"");
    sim_clear();
    sim_broker_answers = true;
    for (int i = 0; i < 900 && !sim_broker_has_mower(); i++) steer_both(0.2, 0, 0.1);
    steer_both(0.2, 0, 1);
    SAID("online");
    sim_broker_answers = false;
    steer_both(0.2, 0, 40);
    SAID("lost");
    CHECK(sim_shaft[0].speed > 1 && !heard("drive_timeout") && !heard("\"type\":\"state\""));

    /* The line is still dead. The mode changes, and the server restarts: the state after that is the new one. */
    CHECK(reported("\"mode\":\"manual\""));
    command("stop\"");
    sim_broker_server = false;
    sim_broker_answers = true;
    wait_login(65);
    sim_run(1);
    CHECK(strcmp(sim_broker_status(), "online") == 0 && reported("\"mode\":\"manual\"")); /* not before the server is there */
    sim_broker_server = true;
    sim_run(0.3);
    CHECK(reported("\"mode\":\"idle\""));

    /* The broker restarts again and again while a person drives over Wi-Fi: no gap, and the state comes after each one. */
    command("manual_start\"");
    steer_both(0.2, 0, 1);
    sim_clear();
    for (int i = 0; i < 4; i++) {
        const int states = sim_broker_states;
        sim_broker_kick = true;
        for (int n = 0; n < 650 && sim_broker_states == states; n++) steer_both(0.2, 0, 0.1);
        CHECK(sim_broker_states == states + 1 && reported("\"mode\":\"manual\",\"control\":\"link\""));
    }
    CHECK(sim_shaft[0].speed > 1 && !heard("drive_timeout"));
    order("stop\"");
    CHECK(all_off());
    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

/* The same commands from each side, in the same modes, with the same answers and the same state after each. */
static void same_command_tests(void)
{
    static const struct { const char *cmd, *answer; } step[] = {
        {"stop\"", "\"state\":\"done\""},
        {"manual_stop\"", "wrong_mode"},
        {"blade\",\"on\":false", "wrong_mode"},
        {"clear_fault\"", "wrong_mode"},
        {"network\"", "\"lte\":{\"up\":true"},
        {"memory\"", "\"internal\":{\"total\":440000,"},
        {"status\"", "\"reset\":\"power_on\""},
        {"tasks\"", "\"count\":40"},
        {"geometry\"", "\"track_width\":0.375"},
        {"dance\"", "unknown_cmd"},
        {"job_start\"", "unknown_cmd"},
        {"path_start\"", "unknown_cmd"},
        {"speed_limit\"", "bad_request"},
        {"speed_limit\",\"limits\":{\"manual\":-1}", "bad_request"},
        {"speed_limit\",\"limits\":{\"manual\":0.6,\"edge\":null}", "\"manual\":0.6"},
        {"manual_start\",\"expires_at\":1", "expired"},
        {"manual_start\"", "\"state\":\"done\""},
        {"manual_start\"", "wrong_mode"},
        {"restart\"", "wrong_mode"},
        {"clear_fault\"", "wrong_mode"},
        {"blade\",\"on\":true,\"rpm\":900", "setpoints"},
        {NULL, "drive"},
        {"blade\",\"on\":true", "bad_request"},
        {NULL, "drive"},
        {"blade\",\"on\":true,\"rpm\":900", "\"state\":\"done\""},
        {NULL, "drive"},
        {"speed_limit\",\"limits\":{\"manual\":0.7}", "\"manual\":0.7"},
        {"blade\",\"on\":false", "\"state\":\"done\""},
        {"manual_stop\"", "\"state\":\"done\""},
        {"manual_start\"", "\"state\":\"done\""},
        {NULL, "fault"},
        {"manual_start\"", "wrong_mode"},
        {"stop\"", "\"state\":\"done\""},
        {"clear_fault\"", "\"state\":\"done\""},
        {"clear_fault\"", "wrong_mode"},
    };
    enum { STEPS = sizeof step / sizeof *step };
    char *answer[STEPS] = {0}, *mode[STEPS] = {0};
    wait_online(30);
    log_in();
    CHECK(sim_link_open(NULL));
    for (int from_server = 0; from_server < 2; from_server++) {
        const control_side_t side = from_server ? CONTROL_SERVER : CONTROL_LINK;
        for (int i = 0; i < STEPS; i++) {
            if (!step[i].cmd && strcmp(step[i].answer, "drive") == 0) {
                for (int n = 0; n < 10; n++) steer_from(side);
                CHECK(sim_shaft[0].speed > 1);
                continue;
            }
            if (!step[i].cmd) {
                sim_shaft[0].blocked = true;
                for (int n = 0; n < 60; n++) steer_from(side);
                sim_shaft[0].blocked = false;
                CHECK(reported("\"mode\":\"fault\"") && all_off());
                continue;
            }
            if (from_server) order(step[i].cmd);
            else command(step[i].cmd);
            sim_run(0.25);
            char *now = read_answer(from_server ? sim_broker_answers_text() : sim_link_output());
            if (!strstr(now, step[i].answer) || (from_server && strcmp(now, answer[i]) != 0)) {
                fprintf(stderr, "%s: %s, over Wi-Fi %s\n", step[i].cmd, now, answer[i] ? answer[i] : "not yet");
                CHECK(!"the same answer");
            }
            cJSON *state = cJSON_Parse(sim_broker_state());
            const char *word = cJSON_GetStringValue(cJSON_GetObjectItem(state, "mode"));
            if (from_server) CHECK(strcmp(word, mode[i]) == 0);
            else mode[i] = strdup(word);
            cJSON_Delete(state);
            if (from_server) free(now);
            else answer[i] = now;
        }
    }

    /* The other side cannot restart a mower that somebody drives. */
    command("manual_start\"");
    order("restart\"");
    ANSWERED("not_in_control");
    command("stop\"");
    CHECK(sim_mutex_errors == 0);
}

static void wait_requests(int count, double seconds)
{
    for (int i = 0; i < seconds * 20 && sim_broker_requests < count; i++) sim_run(0.05);
    CHECK(sim_broker_requests >= count);
}

/* The way of a new firmware over the connection to the server. test_update has the rest. */
static void server_update_tests(void)
{
    static uint8_t image[0x20000];
    sim_broker_refuses_files = true;
    sim_broker_refuses_crash = true; /* an update does not need it */
    wait_online(30);
    log_in();
    SAID("the broker refuses the topic fw/chunk");
    order("ota\",\"version\":\"1.1.0\"");
    ANSWERED("accepted");
    sim_run(20);
    CHECK(sim_broker_requests == 0); /* no answer can come */
    sim_broker_refuses_files = false;
    sim_broker_kick = true;
    wait_requests(1, 40);
    sim_run(1);
    ANSWERED("download_failed");
    CHECK(sim_broker_last_part == 0);

    /* The server goes away in the middle, and then the line. The mower does not start again from the first part. */
    sim_broker_file_size = read_firmware("1.1.0", image, sizeof image);
    sim_broker_file = image;
    order("ota\",\"version\":\"1.1.0\"");
    while (sim_broker_last_part < 2) sim_run(0.02);
    sim_broker_server = false;
    sim_run(30);
    CHECK(!answered("failed"));
    sim_broker_server = true;
    const int before = sim_broker_requests;
    while (sim_broker_last_part < 5) sim_run(0.02);
    CHECK(sim_broker_requests < before + 6);
    sim_internet_dead = true;
    sim_run(30);
    order("stop\"");
    sim_internet_dead = false;
    sim_run(60);
    ANSWERED("\"cancelled\"");
    ANSWERED("\"cmd\":\"stop\",\"ok\":true");

    /* All parts come. The sim has no file for a restart, so the test ends there. */
    const int logins = sim_broker_logins;
    order("restart\"");
    ANSWERED("\"done\"");
    order("ota\",\"version\":\"1.1.0\"");
    ANSWERED("\"busy\"");
    CHECK(logins == sim_broker_logins && sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

static void (*s_meanwhile)(void);

/* Starts an update again and again, and stops each one near its end. Returns the seconds of the parts. */
static double load_parts(int rounds)
{
    double seconds = 0;
    for (int i = 0; i < rounds; i++) {
        const int before = sim_broker_requests;
        sim_broker_last_part = 0;
        order("ota\",\"version\":\"1.1.0\"");
        ANSWERED("accepted");
        const int64_t start = esp_timer_get_time();
        order(i % 2 ? "status\"" : "geometry\"");
        ANSWERED(i % 2 ? "\"uptime\"" : "\"busy\"");
        while (sim_broker_last_part < 6) {
            if (s_meanwhile) s_meanwhile();
            sim_run(0.02);
            CHECK(esp_timer_get_time() - start < 10000000);
        }
        seconds += (esp_timer_get_time() - start) / 1e6;
        CHECK(sim_broker_requests == before + 7); /* no part came twice */
        order("stop\""); /* the answer is there after 0.25 s */
        ANSWERED("\"cmd\":\"stop\",\"ok\":true");
        const int stopped = sim_broker_requests;
        sim_run(1);
        CHECK(sim_broker_requests == stopped);
    }
    return seconds;
}

/* The corrections and the measurements go on during an update. They hold up neither its parts nor the stop of the motors. */
static void update_corrections_tests(void)
{
    static uint8_t image[0x20000];
    sim_broker_file_size = read_firmware("1.1.0", image, sizeof image);
    sim_broker_file = image;
    sim_caster_login = FIRST_LOGIN_BASE64;
    wait_online(30);
    log_in();
    const double alone = load_parts(10);

    sim_gnss_kind = "SINGLE";
    order(FIRST_LOGIN);
    wait_corrections(30);
    sim_broker_clear_telemetry();
    const int corrections_before = sim_caster_corrections;
    const double together = load_parts(10);
    printf("60 parts: %.1f s alone, %.1f s with corrections\n", alone, together);
    CHECK(together < alone * 1.1 + 0.5);
    CHECK(sim_caster_corrections > corrections_before + 20 && sim_caster_tries == 1);
    CHECK(strlen(sim_broker_telemetry()) > 0);
    check_corrections(20);

    /* The update comes while the wheels still turn. The motors stop as fast as without it, and only then the first part comes. */
    CHECK(sim_link_open(NULL));
    double takes[2];
    for (int with = 0; with < 2; with++) {
        command("manual_start\"");
        steer(0.3, 0, 5);
        CHECK(sim_shaft[0].speed > 1);
        CHECK(sim_power(0) != 0);
        const int before = sim_broker_requests;
        const int64_t start = esp_timer_get_time();
        sim_link_send(with ? "{\"type\":\"cmd\",\"data\":{\"id\":\"halt-1\",\"cmd\":\"manual_stop\"}}" : "{\"type\":\"cmd\",\"data\":{\"id\":\"halt-0\",\"cmd\":\"manual_stop\"}}");
        if (with) sim_broker_send("{\"id\":\"rolling\",\"cmd\":\"ota\",\"version\":\"1.1.0\"}", false);
        while (!all_off()) {
            sim_run(0.005);
            CHECK(sim_broker_requests == before && esp_timer_get_time() - start < 5000000);
        }
        takes[with] = (esp_timer_get_time() - start) / 1e6;
        if (with) wait_requests(before + 1, 10);
        if (with) order("stop\"");
        sim_run(3);
    }
    printf("motors off: %.2f s alone, %.2f s with an update\n", takes[0], takes[1]);
    CHECK_NEAR(takes[1], takes[0], 0.15);
    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

/* The fields of an object in this order, and no others */
static void has_fields(const cJSON *object, const char *names)
{
    char found[200] = "";
    const cJSON *field;
    cJSON_ArrayForEach(field, object) {
        strcat(found, field->string);
        strcat(found, " ");
    }
    if (strcmp(found, names) != 0) fprintf(stderr, "fields: %s\n", found);
    CHECK(strcmp(found, names) == 0);
}

/* The result of a command of the server, to delete. */
static cJSON *ask(const char *cmd)
{
    order(cmd);
    const char *text = sim_broker_answers_text();
    ANSWERED("\"state\":\"done\"");
    CHECK(strlen(text) <= 4096);
    cJSON *ack = cJSON_Parse(strstr(text, "{\"id\":")), *result = cJSON_DetachItemFromObject(ack, "result");
    CHECK(result);
    cJSON_Delete(ack);
    return result;
}

static double number(const cJSON *object, const char *name)
{
    const cJSON *field = cJSON_GetObjectItem(object, name);
    CHECK(cJSON_IsNumber(field));
    return field->valuedouble;
}

#define RESERVE 45000 /* for the rest of the mower */

/* The connection to the server ends, and the phone drives on until the next login. */
static void lose_server(double seconds)
{
    sim_broker_kick = true;
    for (double t = 0; t < 5 && sim_broker_has_mower(); t += 0.1) steer(0.3, 0, 0.1);
    CHECK(!sim_broker_has_mower());
    for (double t = 0; t < seconds && !sim_broker_has_mower(); t += 0.1) {
        steer(0.3, 0, 0.1);
        CHECK(sim_power(0) != 0);
    }
}

static void start_drive(void)
{
    command("manual_start\"");
    steer(0.3, 0, 1);
    CHECK(sim_power(0) != 0);
}

/* The setpoints end. */
static void motors_stop_in_time(void)
{
    const int64_t start = esp_timer_get_time();
    while (!all_off()) {
        sim_run(0.01);
        CHECK(esp_timer_get_time() - start < 600000);
    }
    command("stop\"");
    sim_run(1);
}

/* A login needs its memory with 0, 1 and 2 phones on the direct link, and nothing ever takes the reserve. */
static void connection_memory_tests(void)
{
    static uint8_t image[0x20000];
    sim_free_memory = sim_lowest_memory = 193000;
    sim_memory_counts = true;
    wait_online(30);
    log_in();

    /* No phone. One that comes while the login runs waits for its end. */
    sim_broker_kick = true;
    sim_broker_answers = false;
    for (int i = 0; i < 100 && !sim_broker_logs_in(); i++) sim_run(0.1);
    CHECK(sim_broker_logs_in() && !sim_link_open(NULL));
    sim_broker_answers = true;
    wait_login(65);
    sim_run(0.2);
    CHECK(sim_link_open(NULL));

    /* One phone, which drives. */
    start_drive();
    lose_server(65);
    CHECK(sim_broker_has_mower());
    motors_stop_in_time();

    /* An allocation fails in the middle: of a second phone, and of the login. The drive goes on, and the next try gets the memory. */
    for (sim_no_memory_t what = SIM_NO_TLS; what <= SIM_NO_LOGIN; what++) {
        start_drive();
        sim_no_memory = what;
        sim_handshake_s = 0.1;
        const bool login = what >= SIM_NO_CLIENT;
        if (login) lose_server(8);
        else CHECK(!sim_link_open(NULL));
        CHECK(sim_broker_has_mower() != login && sim_link_is_open());
        steer(0.3, 0, 0.5);
        CHECK(sim_power(0) != 0);
        motors_stop_in_time();
        sim_no_memory = SIM_MEMORY_GOOD;
        sim_handshake_s = 0;
        wait_login(65);
        sim_run(0.2);
    }

    /* Two phones: the first one is lost, and its connection did not end yet. A third one gets no place. */
    sim_client_alive = false;
    CHECK(sim_link_open(NULL));
    sim_client_alive = true;
    CHECK(!sim_link_open(NULL));
    start_drive();
    lose_server(1);
    CHECK(!sim_broker_has_mower() && !sim_link_open(NULL));
    for (int i = 0; i < 650 && !sim_broker_has_mower(); i++) steer(0.3, 0, 0.1);
    CHECK(sim_broker_has_mower() && sim_power(0) != 0);
    motors_stop_in_time();
    CHECK(sim_lowest_memory == 193000 - 2 * 35000 - 68000);

    /* An update with two phones. The connection ends in the middle, and the next login fails too. The download goes on. */
    sim_free_memory = 185000;
    sim_broker_file_size = read_firmware("1.1.0", image, sizeof image);
    sim_broker_file = image;
    sim_broker_last_part = 0;
    order("ota\",\"version\":\"1.1.0\"");
    ANSWERED("accepted");
    while (sim_broker_last_part < 2) sim_run(0.02);
    const int before = sim_broker_requests;
    sim_no_memory = SIM_NO_LOGIN;
    sim_broker_kick = true;
    sim_run(5);
    CHECK(!sim_broker_has_mower() && all_off());
    sim_no_memory = SIM_MEMORY_GOOD;
    wait_login(65);
    for (int i = 0; i < 1000 && sim_broker_last_part < 5; i++) sim_run(0.02);
    CHECK(sim_broker_last_part >= 5 && sim_broker_requests < before + 6);
    order("stop\"");
    ANSWERED("\"cmd\":\"stop\",\"ok\":true");
    CHECK(all_off());
    sim_run(1);

    /* A phone and a login at the same moment, with memory for one of them. */
    sim_link_leave();
    sim_run(1);
    sim_free_memory = 184000; /* one connection is still there */
    sim_broker_kick = true;
    sim_handshake_s = 2.5; /* the login wants to start meanwhile */
    while (sim_broker_has_mower()) sim_run(0.02);
    CHECK(sim_link_open(NULL));
    CHECK(!sim_broker_has_mower() && !sim_broker_logs_in());
    sim_handshake_s = 0;
    wait_login(65);
    CHECK(sim_link_is_open());

    printf("lowest free memory: %u\n", (unsigned)sim_lowest_memory);
    CHECK(sim_lowest_memory >= RESERVE);
    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

static void condition_tests(void)
{
    wait_online(30);
    log_in();
    sim_run(12); /* a second measurement */

    cJSON *status = ask("status\"");
    has_fields(status, "uptime reset clock temperature load gateway log_level crash_report parts ");
    has_fields(cJSON_GetObjectItem(status, "parts"), "motors gnss gateway modem wifi ");
    CHECK(number(status, "uptime") >= 12 && cJSON_IsTrue(cJSON_GetObjectItem(status, "clock")));
    CHECK_NEAR(number(status, "temperature"), 48.5, 0.01);
    CHECK_NEAR(cJSON_GetArrayItem(cJSON_GetObjectItem(status, "load"), 0)->valuedouble, 12, 0.11);
    CHECK_NEAR(cJSON_GetArrayItem(cJSON_GetObjectItem(status, "load"), 1)->valuedouble, 30, 0.11);
    const cJSON *part;
    cJSON_ArrayForEach(part, cJSON_GetObjectItem(status, "parts")) CHECK(cJSON_IsTrue(part));
    cJSON_Delete(status);

    /* Forty tasks: the 32 with the least free stack, and the idle tasks. */
    cJSON *tasks = ask("tasks\""), *list = cJSON_GetObjectItem(tasks, "tasks");
    has_fields(tasks, "count tasks ");
    CHECK(number(tasks, "count") == 40 && cJSON_GetArraySize(list) == 32);
    double before = 0;
    const cJSON *task;
    cJSON_ArrayForEach(task, list) {
        has_fields(task, "name core priority cpu stack_free ");
        CHECK(strlen(cJSON_GetObjectItem(task, "name")->valuestring) <= 15 && number(task, "stack_free") > before);
        CHECK(number(task, "cpu") >= 0 && number(task, "cpu") <= 100);
        before = number(task, "stack_free");
    }
    CHECK(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetArrayItem(list, 0), "core")));
    cJSON_Delete(tasks);

    cJSON *memory = ask("memory\"");
    has_fields(memory, "internal psram nvs ");
    has_fields(cJSON_GetObjectItem(memory, "internal"), "total free min_free largest ");
    has_fields(cJSON_GetObjectItem(memory, "psram"), "total free min_free largest ");
    CHECK(number(cJSON_GetObjectItem(memory, "internal"), "min_free") == 60000);
    CHECK_NEAR(number(cJSON_GetObjectItem(memory, "nvs"), "nvs"), 19.8, 0.01);
    CHECK_NEAR(number(cJSON_GetObjectItem(memory, "nvs"), "identity"), 17.9, 0.01);
    cJSON_Delete(memory);

    sim_wifi_client(true);
    sim_wifi_client(true);
    sim_wifi_client(false);
    cJSON *network = ask("network\"");
    has_fields(network, "lte server ntrip wifi ");
    has_fields(cJSON_GetObjectItem(network, "lte"), "up seconds rssi error ");
    has_fields(cJSON_GetObjectItem(network, "server"), "up seconds error ");
    has_fields(cJSON_GetObjectItem(network, "wifi"), "up clients link ");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetObjectItem(network, "server"), "up")));
    CHECK(number(cJSON_GetObjectItem(network, "wifi"), "clients") == 1);
    CHECK(cJSON_IsFalse(cJSON_GetObjectItem(cJSON_GetObjectItem(network, "wifi"), "link")));
    cJSON_Delete(network);

    /* The phone drives, and the server asks all the time: no gap, no extra measurement, no answer kept in memory. */
    CHECK(sim_link_open(NULL));
    sim_run(0.3);
    command("manual_start\"");
    steer_both(0.2, 0, 1);
    sim_clear();
    sim_broker_clear();
    const int measured = sim_measurements;
    for (int i = 0; i < 100; i++) {
        static const char *const name[] = {"status", "tasks", "memory", "network"};
        char text[64];
        snprintf(text, sizeof text, "{\"id\":\"ask-%d\",\"cmd\":\"%s\"}", i, name[i % 4]);
        sim_broker_send(text, false);
        steer_both(0.2, 0, 0.1);
    }
    CHECK(sim_measurements - measured <= 2);
    CHECK(sim_shaft[0].speed > 1 && !heard("drive_timeout"));
    int answers = 0;
    for (const char *c = sim_broker_answers_text(); (c = strstr(c, "\"state\":\"done\"")); c++) answers++;
    CHECK(answers == 100);
    command("stop\"");

    /* Parts that do not answer */
    sim_gnss_connected = false;
    sim_gateway_connected = false;
    sim_bus_broken = true;
    sim_run(20);
    SAID("no answer");
    command("status\"");
    HEARD("\"gateway\":null");
    HEARD("\"parts\":{\"motors\":false,\"gnss\":false,");
    HEARD("\"gateway\":false,\"modem\":null,\"wifi\":true}");

    /* The gateway board comes back without a word, and the mower finds it. */
    sim_clear();
    sim_run(60);
    CHECK(!said("no answer")); /* once is enough */
    sim_gateway_connected = true;
    sim_run(16);
    command("status\"");
    HEARD("\"gateway\":\"rmx-mower-gateway,1.0.0,14d02ee\"");
    HEARD("\"gateway\":true,\"modem\":true,");
    sim_bus_broken = false;

    static const struct { int reason; const char *text; } reset[] = {
        {ESP_RST_SW, "restart"}, {ESP_RST_PANIC, "crash"}, {ESP_RST_TASK_WDT, "watchdog"}, {ESP_RST_BROWNOUT, "brownout"}, {ESP_RST_USB, "usb"},
        {ESP_RST_UNKNOWN, "other"}};
    for (size_t i = 0; i < sizeof reset / sizeof *reset; i++) {
        sim_reset_reason = reset[i].reason;
        CHECK(strcmp(system_meter_ioctl_reset(), reset[i].text) == 0);
    }
    CHECK(sim_mutex_errors == 0);
}

static const char *s_restarted_by;
/* How many values of a metric came since the last clear. */
static int values(const char *name)
{
    char text[80];
    int n = 0;
    snprintf(text, sizeof text, "\"%s\":", name);
    for (const char *c = sim_broker_telemetry(); (c = strstr(c, text)); c++) n++;
    return n;
}

/* The newest value of a metric, or NULL */
static const char *value(const char *name)
{
    static char out[40];
    char text[80];
    const char *last = NULL;
    snprintf(text, sizeof text, "\"%s\":", name);
    for (const char *c = sim_broker_telemetry(); (c = strstr(c, text)); c++) last = c + strlen(text);
    if (!last) return NULL;
    snprintf(out, sizeof out, "%.*s", (int)strcspn(last, ",}"), last);
    return out;
}

#define VALUE(name, expected) do { \
    const char *now = value(name); \
    if (!now || strcmp(now, expected) != 0) fprintf(stderr, "%s: %s\n", name, now ? now : "nothing"); \
    CHECK(now && strcmp(now, expected) == 0); \
} while (0)

/* As the server reads the catalogue: the index, and each part that it names. Returns the number of the metrics without a value since the last clear. */
static int read_catalogue(void)
{
    int missing = 0;
    cJSON *index = cJSON_Parse(sim_broker_part("index"));
    CHECK(index);
    const cJSON *name, *m;
    cJSON_ArrayForEach(name, cJSON_GetObjectItem(index, "parts")) {
        cJSON *part = cJSON_Parse(sim_broker_part(name->valuestring));
        CHECK(part && number(part, "revision") == number(index, "revision"));
        cJSON_ArrayForEach(m, cJSON_GetObjectItem(part, "metrics")) {
            const char *metric = cJSON_GetObjectItem(m, "name")->valuestring;
            if (strchr(metric, '*') || value(metric)) continue;
            fprintf(stderr, "no value of %s\n", metric);
            missing++;
        }
        cJSON_Delete(part);
    }
    cJSON_Delete(index);
    return missing;
}

static void measurement_tests(void)
{
    wait_online(30);
    log_in();
    sim_run(3);
    CHECK(sim_broker_parts == 10 && read_catalogue() == 0); /* the first message has each metric */
    CHECK(strlen(value("position.lat")) > 10 && strcmp(value("position.heading"), "null") == 0);
    VALUE("direct.rssi", "null");
    VALUE("blade.on", "false");
    VALUE("signal.rssi", "-71");
    VALUE("usage.total.up", "5000");
    VALUE("usage.total.down", "7000");
    VALUE("system.memory.min_free", "60000");
    VALUE("system.temperature", "48.5");
    CHECK(values("usage.mqtt.up.status") == 1 && values("usage.mqtt.down.mower/status/server") == 1);

    /* In idle: each 10 s, and each minute. */
    sim_wifi_client(true);
    sim_wifi_client(true);
    CHECK(sim_link_open(NULL));
    sim_run(20);
    sim_broker_clear_telemetry();
    sim_run(120);
    CHECK(values("battery.v") == 12 && values("battery.pct") == 12 && values("system.cpu") == 12 && values("usage.total.up") == 2 && values("signal.rssi") == 2);
    VALUE("direct.rssi", "-41"); /* the phone, and not the first device */
    CHECK(values("usage.mqtt.up.status") == 0 && values("usage.mqtt.up.telemetry") == 2);

    /* The count of the telemetry is the one of the broker. The newest message is not in it. */
    const int bytes = sim_broker_telemetry_bytes;
    sim_run(61);
    CHECK(atoi(value("usage.mqtt.up.telemetry")) >= bytes && atoi(value("usage.mqtt.up.telemetry")) < sim_broker_telemetry_bytes);

    /* The chip of the Wi-Fi does not answer. */
    sim_wifi_silent = true;
    sim_run(25);
    VALUE("direct.rssi", "null");
    sim_wifi_silent = false;

    /* A person drives: each second, and the setpoints have no gap. */
    command("manual_start\"");
    sim_broker_clear_telemetry();
    sim_clear();
    steer(0.2, 0, 60);
    CHECK(values("drive.left.speed") >= 59 && values("drive.left.speed") <= 61 && values("battery.v") >= 59 && !heard("drive_timeout"));
    CHECK(values("system.cpu") == 6 && values("battery.pct") == 6 && values("signal.rssi") == 1);
    CHECK_NEAR(atof(value("drive.left.speed")), 0.2, 0.01);
    HEARD("\"signal.rssi\":-71");
    CHECK(!heard("system.cpu")); /* the phone gets the same metrics each time */

    /* A short hole: at most one old message, no flood. After a new start of the link, everything again. */
    sim_internet_dead = true;
    steer(0.2, 0, 5);
    sim_internet_dead = false;
    sim_broker_clear_telemetry();
    steer(0.2, 0, 3);
    CHECK(values("battery.v") >= 2 && values("battery.v") <= 5);
    const int parts = sim_broker_parts;
    sim_broker_restarts = 1;
    sim_broker_clear_telemetry();
    steer(0.2, 0, 3);
    CHECK(sim_broker_parts == parts + 10 && read_catalogue() == 0 && values("usage.mqtt.up.status") == 1);

    /* An answer does not wait for the catalogue. */
    sim_broker_restarts = 1;
    sim_run(0.2);
    order("stop\"");
    ANSWERED("\"state\":\"done\"");
    CHECK(sim_mutex_errors == 0);
}

/* A number of the newest telemetry over Wi-Fi. NAN: null */
static double seen(const char *name)
{
    char text[80];
    const char *last = NULL;
    snprintf(text, sizeof text, "\"%s\":", name);
    for (const char *c = sim_link_output(); (c = strstr(c, text)); c++) last = c + strlen(text);
    CHECK(last);
    return *last == 'n' ? NAN : atof(last);
}

/* How far the reported place is from the middle of the axle, in m */
static double away(void)
{
    const double north = 111195, east = north * cos(sim_axle_latitude * M_PI / 180);
    return hypot((seen("position.lat") - sim_axle_latitude) * north, (seen("position.lon") - sim_axle_longitude) * east);
}

/* Drives and then waits until it stands. Returns the largest distance of the reported place meanwhile. The heading must be right at the end. */
static double go(double v, double w, double seconds, double degrees)
{
    double worst = 0;
    for (int i = 0; i < seconds * 10 + 15; i++) {
        sim_clear();
        if (i < seconds * 10) steer(v, w, 0.1);
        else sim_run(0.1);
        sim_run(0.15);
        worst = fmax(worst, away());
    }
    const double off = fabs(remainder(seen("position.heading") - sim_axle_heading, 360));
    printf("v %g w %g: heading off by %.2f degrees, place at most by %.3f m, at the end by %.3f m\n", v, w, off, worst, away());
    CHECK(off < degrees && away() < 0.18 * degrees / 57 + 0.002);
    return worst;
}

/* How many messages of this stream came to the side, and whether their samples follow each other. samples: all of them */
static int follow_stream(control_side_t side, const char *session, int *samples)
{
    char start[96];
    int messages = 0, next = -1;
    snprintf(start, sizeof start, "{\"session\":\"%s\"", session);
    *samples = 0;
    for (const char *c = side == CONTROL_SERVER ? sim_broker_samples() : sim_link_output(); (c = strstr(c, start)); c++) {
        cJSON *json = cJSON_Parse(c);
        CHECK(json);
        const int index = number(json, "index"), count = cJSON_GetArraySize(cJSON_GetObjectItem(json, "samples"));
        if (next >= 0 && index != next) fprintf(stderr, "%s: sample %d, and not %d\n", session, index, next);
        CHECK(next < 0 || index == next);
        next = index + count;
        *samples += count;
        messages++;
        cJSON_Delete(json);
    }
    return messages;
}

/* The s until the wheels have no power */
static double time_to_stop(void)
{
    double seconds = 0;
    for (; !all_off() && seconds < 5; seconds += 0.01) sim_run(0.01);
    return seconds;
}

static void stream_tests(void)
{
    int samples, more;
    wait_online(30);
    log_in();
    CHECK(sim_running("monitor") == 0);
    CHECK(sim_link_open(NULL));
    command("monitor_start\",\"session\":\"early\",\"metrics\":[\"battery.v\"],\"rate\":10,\"hold\":1");
    HEARD("\"ok\":true,\"state\":\"done\",\"result\":{\"budget\":400,\"used\":10}");
    sim_clear();
    sim_run(1.5);
    CHECK(follow_stream(CONTROL_LINK, "early", &samples) == 5 && samples == 10 && sim_running("monitor") == 0);

    /* 100 values of the battery per second for a minute, without a gap. The server asks for more time every 5 s. */
    sim_broker_clear_samples();
    for (int i = 0; i < 12; i++) {
        order("monitor_start\",\"session\":\"m-1\",\"metrics\":[\"battery.v\"],\"rate\":100");
        ANSWERED("\"used\":100");
        sim_run(4.75);
    }
    CHECK(follow_stream(CONTROL_SERVER, "m-1", &samples) >= 298 && samples >= 5960 && samples <= 6000);
    sim_run(10);
    follow_stream(CONTROL_SERVER, "m-1", &samples);
    CHECK(samples >= 6480 && samples <= 6500 && sim_running("monitor") == 0);

    /* Bad commands. Each answer tells the budget. */
    static const char *const bad[] = {"\"metrics\":[\"battery.v\"],\"rate\":10", "\"session\":\"a b\",\"metrics\":[\"battery.v\"],\"rate\":10",
                                      "\"session\":\"x\",\"metrics\":\"battery.v\",\"rate\":10", "\"session\":\"x\",\"metrics\":[\"battery.v\"],\"rate\":10.5",
                                      "\"session\":\"x\",\"metrics\":[\"battery.v\"],\"rate\":10,\"hold\":61", "\"session\":\"x\",\"metrics\":[\"battery.v\"],\"rate\":10,\"hold\":0",
                                      "\"session\":\"x\",\"metrics\":[\"battery.x\"],\"rate\":10", "\"session\":\"x\",\"metrics\":[\"battery.v\"],\"rate\":7"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char text[200];
        snprintf(text, sizeof text, "monitor_start\",%s", bad[i]);
        order(text);
        ANSWERED("\"error\":\"bad_request\"");
        ANSWERED("\"result\":{\"budget\":400,\"used\":0}");
    }
    order("monitor_stop\",\"session\":\"a b\"");
    ANSWERED("bad_request");
    order("monitor_stop\",\"session\":\"none\"");
    ANSWERED("\"state\":\"done\"");

    /* At the limit, on both connections, with every kind of value. A person drives with the blade: no gap in the setpoints. */
    #define FOUR "\"metrics\":[\"battery.v\",\"drive.left.speed\",\"drive.right.rpm\",\"blade.rpm\"],\"rate\":50,\"hold\":60"
    command("manual_start\"");
    steer(0.2, 0, 1);
    command("blade\",\"on\":true,\"rpm\":2000");
    order("monitor_start\",\"session\":\"big\"," FOUR);
    ANSWERED("\"used\":200");
    command("monitor_start\",\"session\":\"big\",\"metrics\":[\"battery.v\"],\"rate\":100,\"hold\":60");
    HEARD("\"used\":300");
    command("monitor_start\",\"session\":\"places\",\"metrics\":[\"position.lat\",\"position.lon\",\"position.heading\",\"position.alt\",\"position.speed\","
            "\"gnss.fix\",\"gnss.accuracy\",\"usage.total.up\",\"usage.mqtt.up.state\",\"usage.mqtt.down.cmd\"],\"rate\":10,\"hold\":60");
    HEARD("\"used\":400");
    command("monitor_start\",\"session\":\"one\",\"metrics\":[\"usage.total.up\"],\"rate\":1");
    HEARD("\"error\":\"over_budget\"");
    HEARD("\"result\":{\"budget\":400,\"used\":400}");
    steer(0.2, 0, 1);
    sim_clear();
    sim_broker_clear_samples();
    const double turns = sim_shaft[0].turns;
    steer(0.2, 0, 20);
    CHECK_NEAR((sim_shaft[0].turns - turns) / 20, 0.2 * 66 / (3.14159 * 0.30), 0.3);
    CHECK(!heard("\"event\"") && follow_stream(CONTROL_LINK, "big", &samples) >= 99 && samples >= 1980);
    CHECK(follow_stream(CONTROL_LINK, "places", &more) >= 99 && more >= 198);
    CHECK(follow_stream(CONTROL_SERVER, "big", &samples) >= 99 && samples >= 990);
    CHECK_NEAR(atof(strstr(sim_broker_samples(), "\"samples\":[[") + 12), 12.4, 0.4);
    CHECK_NEAR(atof(strchr(strstr(sim_broker_samples(), "\"samples\":[["), ',') + 1), 0.2, 0.02);

    /* The setpoints stop: so do the wheels, as without a stream. */
    sim_clear();
    double seconds = time_to_stop();
    CHECK(seconds >= 0.25 && seconds <= 0.35); /* the last setpoint is 0.1 s old */
    sim_run(0.1);
    HEARD("\"event\":\"drive_timeout\"");
    steer(0.2, 0, 1);
    sim_clear();
    command("stop\"");
    CHECK(all_off());

    /* The same with a line that takes nothing more, and with a phone that does not read. */
    command("manual_start\"");
    steer(0.2, 0, 1);
    sim_internet_dead = true;
    sim_clear();
    steer(0.2, 0, 6);
    CHECK(!heard("\"event\"") && !all_off() && follow_stream(CONTROL_LINK, "big", &samples) >= 29);
    seconds = time_to_stop();
    CHECK(seconds >= 0.25 && seconds <= 0.35);
    steer(0.2, 0, 1);
    sim_client_alive = false;
    sim_send_blocks = true;
    seconds = time_to_stop();
    CHECK(seconds <= 0.35);
    sim_client_alive = true;
    sim_send_blocks = false;
    sim_internet_dead = false;
    sim_run(8);

    /* A stream ends with its connection, and the other side keeps its own. */
    order("stop\"");
    order("monitor_stop\"");
    CHECK(sim_link_open(NULL));
    command("monitor_stop\"");
    CHECK(sim_running("monitor") == 0);
    command("monitor_start\",\"session\":\"phone\",\"metrics\":[\"battery.v\"],\"rate\":10,\"hold\":60");
    order("monitor_start\",\"session\":\"server\",\"metrics\":[\"battery.v\"],\"rate\":20,\"hold\":60");
    ANSWERED("\"used\":30");
    sim_link_leave();
    sim_run(1);
    order("monitor_start\",\"session\":\"server\",\"metrics\":[\"battery.v\"],\"rate\":20,\"hold\":60");
    ANSWERED("\"used\":20");
    sim_broker_restarts = 1;
    sim_run(0.5);
    CHECK(sim_running("monitor") == 0);

    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

static bool logged(const char *text) { return strstr(sim_broker_log(), text) != NULL; }
#define LOGGED(text) do { if (!logged(text)) { fprintf(stderr, "%s", sim_broker_log()); CHECK(logged(text)); } } while (0)

/* A mistake of a programmer: a short login in free text. The logs for the server do not hold it. */
static void corrections_log_tests(void)
{
    static const char TAG[] = "test";
    wait_online(30);
    log_in();
    order(CASTER("caster.example", "2101", "MOUNT", "anna7", "anna7-\xC3\xA4" "1q"));
    ANSWERED("\"ok\":true");
    sim_run(1);
    sim_broker_clear_log();
    ESP_LOGE(TAG, "one anna7-\xC3\xA4" "1q end");
    ESP_LOGE(TAG, "two %s end", "YW5uYTc6YW5uYTctw6QxcQ==");
    ESP_LOGE(TAG, "three anna7 end");
    sim_run(5);
    LOGGED("one *** end");
    LOGGED("two *** end");
    LOGGED("three *** end");
    CHECK(!logged("anna7") && !logged("1q"));

    /* The next login counts at once, and a removed one is still a secret. */
    order(CASTER("caster.example", "2101", "MOUNT", "bert8", "pw-9z"));
    sim_run(1);
    order("ntrip_clear\"");
    sim_run(1);
    ESP_LOGE(TAG, "four bert8 pw-9z end");
    sim_run(5);
    LOGGED("four *** *** end");
}

/* Reads the log as the server does. Returns the lines since the last clear, and how many numbers are missing between them. */
static int read_log(int *missing)
{
    int lines = 0, next = -1;
    *missing = 0;
    for (const char *c = sim_broker_log(); *c; c = strchr(c, '\n') + 1) {
        cJSON *json = cJSON_ParseWithLength(c, strchr(c, '\n') - c);
        CHECK(json && number(json, "boot") == 1);
        const int index = number(json, "index");
        CHECK(next < 0 || index >= next);
        if (next >= 0) *missing += index - next;
        next = index + cJSON_GetArraySize(cJSON_GetObjectItem(json, "lines"));
        lines += next - index;
        cJSON_Delete(json);
    }
    return lines;
}

static void write_another(void) { ESP_LOGE("test", "in the middle"); }

static void log_tests(void)
{
    static const char TAG[] = "test";
    int missing;
    /* From before the login: only what is serious. */
    wait_online(30);
    log_in();
    sim_run(3);
    LOGGED("{\"boot\":1,\"index\":0,\"lines\":[{\"uptime\":0.");
    LOGGED(",\"time\":null,\"level\":\"warning\",\"part\":\"link\",\"text\":\"no Wi-Fi network: no password is stored. Type wifi <password>\"}");
    CHECK(!logged("\"info\"") && said("motor side ready") == false);

    /* A warning is there within 3 s, whole, and the longest one is cut. */
    sim_broker_clear_log();
    ESP_LOGW(TAG, "a \"quoted\" \\ line\nand \xC3\xA4 %d", 7);
    char all[401];
    memset(all, 'x', 400);
    all[400] = 0;
    ESP_LOGE(TAG, "%.220s", all);
    ESP_LOGI(TAG, "not serious");
    sim_run(3);
    LOGGED("\"level\":\"warning\",\"part\":\"test\",\"text\":\"a \\\"quoted\\\" \\\\ line\"}");
    all[200] = 0;
    char longest[440];
    snprintf(longest, sizeof longest, "\"text\":\"%s\"}", all);
    LOGGED(longest);
    CHECK(!logged("not serious") && read_log(&missing) == 2);

    /* The level, from each side */
    CHECK(sim_link_open(NULL));
    order("log_level\",\"level\":\"info\",\"seconds\":5");
    ANSWERED("\"result\":{\"level\":\"info\",\"seconds\":5}");
    ESP_LOGI(TAG, "one of more lines");
    order("status\"");
    ANSWERED("\"log_level\":\"info\"");
    sim_run(5);
    ESP_LOGI(TAG, "too late");
    command("status\"");
    HEARD("\"log_level\":\"warning\"");
    command("log_level\",\"level\":\"error\",\"seconds\":1");
    HEARD("\"result\":{\"level\":\"error\",\"seconds\":null}");
    sim_run(2);
    ESP_LOGW(TAG, "only a warning");
    command("log_level\",\"level\":\"debug\"");
    HEARD("\"result\":{\"level\":\"debug\",\"seconds\":600}");
    command("log_level\",\"level\":\"warning\"");
    HEARD("\"result\":{\"level\":\"warning\",\"seconds\":null}");
    static const char *const bad[] = {"\"level\":\"all\"", "\"seconds\":5", "\"level\":\"info\",\"seconds\":0", "\"level\":\"info\",\"seconds\":3601", "\"level\":4"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char text[80];
        snprintf(text, sizeof text, "log_level\",%s", bad[i]);
        order(text);
        ANSWERED("bad_request");
    }
    sim_run(3);
    LOGGED("one of more lines");
    CHECK(!logged("too late") && !logged("only a warning"));

    /* Mistakes of a programmer: each secret in free text, in JSON, and at the end of a line that is too long */
    CHECK(logbook_start_init() == ESP_OK && logbook_secret_init() == ESP_OK);
    static const char *const secret[] = {"a-test-password", "surveyor7", "corr3ct horse", "c3VydmV5b3I3OmNvcnIzY3QgaG9yc2U=", "BCDF-GHJK", "7f3kQm2vXr9TzLp4WbNc8YhSd6JgEa1u", "490154203237518"};
    logbook_secret_set(LOGBOOK_NTRIP_USER, "an old name");
    logbook_secret_set(LOGBOOK_NTRIP_USER, secret[1]);
    logbook_secret_set(LOGBOOK_NTRIP_PASSWORD, secret[2]);
    logbook_secret_set(LOGBOOK_NTRIP_LOGIN, secret[3]);
    char *pem = read_certificate("mower");
    const char *key = strstr(pem, "PRIVATE KEY-----\n");
    CHECK(key);
    key += strlen("PRIVATE KEY-----\n");
    char line_of_key[65];
    snprintf(line_of_key, sizeof line_of_key, "%.64s", key);
    sim_run(20);
    sim_broker_clear_log();
    sim_run(1);
    for (size_t i = 0; i <= sizeof secret / sizeof *secret; i++) {
        const char *s = i < sizeof secret / sizeof *secret ? secret[i] : line_of_key;
        ESP_LOGE(TAG, "first %u: it is %s here", (unsigned)i, s);
        ESP_LOGE(TAG, "{\"value\":\"%s\"}", s);
        for (int room = 120; room < 200; room += 9) {
            ESP_LOGE(TAG, "%.*s %s", room, "words and words and words and words and words and words and words and words and words and words and words and words and words and "
                     "words and words and words and words and words and words and words", s);
        }
        for (int room = 350; room < 400; room += 11) ESP_LOGE(TAG, "%.*s %s", room, "- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - "
                     "- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - "
                     "- - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - ", s);
        sim_run(18);
    }
    ESP_LOGE(TAG, "%s", pem);
    ESP_LOGE(TAG, "it can be %s", strstr(pem, "-----BEGIN"));
    sim_run(20);
    LOGGED("first 0: it is *** here");
    LOGGED("first 7: it is *** here");
    CHECK(read_log(&missing) > 125 && missing == 0);
    for (size_t i = 0; i < sizeof secret / sizeof *secret; i++) {
        char start[9];
        snprintf(start, sizeof start, "%.8s", secret[i]);
        if (logged(start)) fprintf(stderr, "secret %u is in the log\n", (unsigned)i);
        CHECK(!logged(start));
    }
    line_of_key[8] = 0;
    CHECK(!logged(line_of_key) && !logged("PRIVATE") && !logged("MII"));
    free(pem);

    /* A line that comes while another one is written is lost, and it leaves a gap. */
    sim_broker_clear_log();
    ESP_LOGE(TAG, "before");
    type("status", 0.1);
    int lost, lost_before;
    CHECK(sscanf(strstr(sim_output(), "\nlog: "), "\nlog: 1 lines wait for the server, %d lost", &lost_before) == 1);
    logbook_level_set(LOGBOOK_INFO, 0); /* without an end, the hook asks for the time only while it writes */
    sim_time_asked = write_another;
    ESP_LOGE(TAG, "around");
    ESP_LOGE(TAG, "after");
    logbook_level_set(LOGBOOK_WARNING, 0);
    sim_run(20);
    CHECK(read_log(&missing) == 3 && missing == 1 && !logged("in the middle"));

    /* A flood while a person drives through the server, with the line at its limit. */
    order("manual_start\"");
    steer_both(0, 0.2, 2);
    sim_broker_clear_log();
    sim_clear();
    const double turns = sim_shaft[0].turns;
    for (int i = 0; i < 200; i++) {
        for (int n = 0; n < 20; n++) ESP_LOGE(TAG, "line %d of a flood", i * 20 + n);
        if (i % 50 == 0) sim_clear(); /* the console of the test is full after some seconds */
        steer_both(0, 0.2, 0.1);
    }
    CHECK_NEAR((sim_shaft[0].turns - turns) / 20, 0.2 * 66 / (3.14159 * 0.30), 0.3);
    CHECK(!strstr(sim_broker_events(), "drive_timeout") && strlen(sim_broker_log()) <= 16384);
    sim_broker_clear();
    double seconds = esp_timer_get_time() * 1e-6;
    sim_broker_send("{\"id\":\"flood\",\"cmd\":\"stop\"}", false);
    for (int i = 0; i < 100 && !answered("\"id\":\"flood\""); i++) sim_run(0.01);
    CHECK(all_off() && esp_timer_get_time() * 1e-6 - seconds <= 0.25);
    type("status", 0.1);
    int waiting;
    CHECK(sscanf(strstr(sim_output(), "\nlog: "), "\nlog: %d lines wait for the server, %d lost", &waiting, &lost) == 2);
    CHECK(waiting > 150 && waiting < 400 && lost > 3500 && lost < 4000);
    for (int i = 0; i < 200 && waiting; i++) {
        type("status", 1);
        CHECK(sscanf(strstr(sim_output(), "\nlog: "), "\nlog: %d lines", &waiting) == 1);
    }
    LOGGED("line 3999 of a flood");
    const int came = read_log(&missing);
    CHECK(waiting == 0 && came + missing <= 4004 && came + missing > 3980); /* the first lines can be lost before the first message, and the line of the bus comes once per minute */

    /* Lines from a time without a connection come later, in their order and with the time when they were made. */
    sim_run(10);
    sim_broker_clear_log();
    sim_broker_answers = false;
    for (int i = 0; i < 40; i++) {
        ESP_LOGW(TAG, "offline line %d", i);
        sim_run(1);
    }
    CHECK(!sim_broker_log()[0]);
    sim_broker_answers = true;
    wait_login(65);
    sim_run(40);
    CHECK(read_log(&missing) >= 40 && missing == 0);
    LOGGED("offline line 0\"");
    LOGGED("offline line 39\"");
    CHECK(!logged("\"time\":null"));
    CHECK(sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

/* How many events of the server have this text */
static int events(const char *text)
{
    int n = 0;
    for (const char *c = sim_broker_events(); (c = strstr(c, text)); c++) n++;
    return n;
}

/* The numbers since the start have no gap and no other order. */
static void check_events(int boot, int count)
{
    char key[64];
    const char *before = sim_broker_events();
    for (int i = 0; i < count; i++) {
        snprintf(key, sizeof key, "{\"boot\":%d,\"seq\":%d,", boot, i);
        const char *at = strstr(sim_broker_events(), key);
        if (!at || at < before) fprintf(stderr, "event %d of %d:\n%s", i, count, sim_broker_events());
        CHECK(at && at >= before && events(key) == 1);
        before = at;
    }
    snprintf(key, sizeof key, "{\"boot\":%d,\"seq\":%d,", boot, count);
    CHECK(events(key) == 0);
}

static void drive_until_timeout(void)
{
    command("manual_start\"");
    steer(0.2, 0, 0.3);
    sim_run(0.5);
    command("stop\"");
}

/* ---- crash report */

#define REPORT (2 * 4096 + 1000)

/* Asks for a part of the report and compares each byte of the answer. */
static void fetch(const char *sha256, const char *id, uint32_t chunk)
{
    char text[200];
    snprintf(text, sizeof text, "{\"request_id\":\"%s\",\"sha256\":\"%s\",\"chunk\":%u}", id, sha256, (unsigned)chunk);
    sim_broker_clear_crash();
    sim_broker_crash("crash/req", text);
    sim_run(1);
    int size;
    const uint8_t *message = sim_broker_chunk(&size);
    const int length = chunk < 2 ? 4096 : 1000;
    uint8_t header[64] = "RMFW\x01\x01\x40", hash[32];
    size_t hash_length;
    header[8] = chunk;
    header[12] = 3;
    header[16] = REPORT & 0xFF;
    header[17] = REPORT >> 8;
    header[20] = length & 0xFF;
    header[21] = length >> 8;
    CHECK(psa_crypto_init() == PSA_SUCCESS && psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)id, strlen(id), hash, sizeof hash, &hash_length) == PSA_SUCCESS);
    memcpy(header + 24, hash, 8);
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, sim_report, REPORT, header + 32, 32, &hash_length) == PSA_SUCCESS);
    CHECK(size == 64 + length && memcmp(message, header, 64) == 0 && memcmp(message + 64, sim_report + chunk * 4096, length) == 0);
}

static void refused(const char *request, const char *id, const char *code)
{
    char text[100];
    int size;
    sim_broker_clear_crash();
    sim_broker_crash("crash/req", request);
    sim_run(1);
    snprintf(text, sizeof text, "res {\"request_id\":\"%s\",\"error\":{\"code\":\"%s\",", id, code);
    CHECK(strncmp(sim_broker_crash_text(), text, strlen(text)) == 0);
    sim_broker_chunk(&size);
    CHECK(size == 0);
}

static bool has_report(void) { return crash_report_exists() && sim_report[0] != 0xFF; }

static void end_at_crash(const char *details)
{
    CHECK(strstr(details, "crash") && sim_mutex_errors == 0 && sim_saves_while_moving == 0);
    puts("crash: all passed");
    fflush(stdout);
    _Exit(0);
}

static void write_report_sum(char out[65])
{
    uint8_t sum[32];
    size_t length;
    CHECK(psa_crypto_init() == PSA_SUCCESS && psa_hash_compute(PSA_ALG_SHA_256, sim_report, REPORT, sum, sizeof sum, &length) == PSA_SUCCESS);
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", sum[i]);
}

/* Ends the program with a forced crash. */
static void crash_tests(void)
{
    char sha256[65], text[600], done[100];
    write_report_sum(sha256);
    snprintf(done, sizeof done, "{\"sha256\":\"%s\"}", sha256);
    wait_online(30);
    log_in();
    CHECK(sim_link_open(NULL));
    sim_run(1);
    snprintf(text, sizeof text, "info {\"boot\":1,\"sha256\":\"%s\",\"size\":%d,\"elf_sha256\":\"14d02ee5a\",\"task\":\"motion\",\"reason\":\"Store access fault at 0x4ff0abcd\"}\n", sha256, REPORT);
    CHECK(strcmp(sim_broker_crash_text(), text) == 0);
    order("status\"");
    ANSWERED("\"crash_report\":true");

    /* The connection breaks in the middle, right after a request. */
    fetch(sha256, "k0", 0);
    fetch(sha256, "k1", 1);
    sim_broker_clear_crash();
    snprintf(text + 300, sizeof text - 300, "{\"request_id\":\"k2\",\"sha256\":\"%s\",\"chunk\":2}", sha256);
    sim_broker_crash("crash/req", text + 300);
    sim_broker_kick = true;
    sim_run(1);
    CHECK(!sim_broker_has_mower() && has_report());
    wait_login(65);
    sim_run(1);
    CHECK(strcmp(sim_broker_crash_text(), text) == 0 && has_report());
    fetch(sha256, "k1-again", 1);
    fetch(sha256, "k2", 2);

    char request[200];
    refused("not JSON", "", "bad_request");
    refused("{\"request_id\":\"a b\"}", "", "bad_request");
    snprintf(request, sizeof request, "{\"request_id\":\"e1\",\"sha256\":\"%s\",\"chunk\":3}", sha256);
    refused(request, "e1", "bad_request");
    snprintf(request, sizeof request, "{\"request_id\":\"e2\",\"sha256\":\"%s\",\"chunk\":0.5}", sha256);
    refused(request, "e2", "bad_request");
    snprintf(request, sizeof request, "{\"request_id\":\"e3\",\"sha256\":\"%064d\",\"chunk\":0}", 0);
    refused(request, "e3", "not_found");

    /* Only the whole report on the server deletes it, and only while nobody drives. */
    snprintf(request, sizeof request, "{\"sha256\":\"%064d\"}", 0);
    sim_broker_crash("crash/done", request);
    sim_broker_crash("crash/done", "{}");
    sim_run(2);
    CHECK(has_report());
    order("manual_start\"");
    steer_both(0, 0.2, 1);
    sim_broker_crash("crash/done", done);
    steer_both(0, 0.2, 2);
    CHECK(has_report() && sim_shaft[0].speed > 0.3);
    type("crash", 0.1);
    SAID("busy");
    order("stop\"");
    order("manual_stop\"");
    sim_run(2);
    CHECK(!has_report() && !crash_report_exists() && sim_report[REPORT - 1] == 0xFF);
    order("status\"");
    ANSWERED("\"crash_report\":false");
    snprintf(request, sizeof request, "{\"request_id\":\"e4\",\"sha256\":\"%s\",\"chunk\":0}", sha256);
    refused(request, "e4", "not_found");
    sim_broker_clear_crash();
    sim_broker_crash("crash/done", done); /* a repeated one */
    sim_broker_kick = true;
    sim_run(1);
    wait_login(65);
    sim_run(2);
    CHECK(!sim_broker_crash_text()[0]);

    /* The other sides do not have the command. */
    order("crash\"");
    ANSWERED("unknown_cmd");
    command("crash\"");
    HEARD("unknown_cmd");
    type("duty 20 20 0 3", 1);
    type("crash", 0.2);
    SAID("busy");
    type("stop", 2);
    sim_crash = end_at_crash;
    type("crash", 2);
    CHECK(!"a crash");
}

static void damaged_crash_tests(void)
{
    CHECK(!crash_report_exists() && sim_report[0] == 0xFF && sim_report[REPORT - 1] == 0xFF);
    wait_online(30);
    log_in();
    sim_run(3);
    CHECK(!sim_broker_crash_text()[0]);
    LOGGED("the crash report is damaged");
    order("status\"");
    ANSWERED("\"crash_report\":false");
}

/* 200 warnings per second, and the server fetches the crash report at the same time. */
static void log_and_fetch(void)
{
    static unsigned n;
    static char text[200], sha256[65];
    if (!sha256[0]) write_report_sum(sha256);
    for (int i = 0; i < 4; i++) ESP_LOGW("test", "line %u of many", n++);
    if (n % 40 != 0) return;
    snprintf(text, sizeof text, "{\"request_id\":\"m%u\",\"sha256\":\"%s\",\"chunk\":%u}", n, sha256, n / 40 % 3);
    sim_broker_crash("crash/req", text);
}

static void stop_for_crash_update_restart(void)
{
    FILE *file = fopen(CERTIFICATES "/crash_update_report.bin", "wb");
    CHECK(file && fwrite(sim_report, REPORT, 1, file) == 1 && fclose(file) == 0);
    CHECK(sim_saves_while_moving == 0 && sim_mutex_errors == 0);
    puts("crash_update: all passed");
    fflush(stdout);
    sim_firmware_save(CERTIFICATES "/crash_update_flash.bin");
    _Exit(0);
}

/* The logs and a crash report do not delay an update, and the update does not lose the report. Ends the program with the restart into the new version. */
static void crash_update_tests(void)
{
    static uint8_t image[0x20000];
    sim_broker_file_size = read_firmware("1.1.0", image, sizeof image);
    sim_broker_file = image;
    wait_online(30);
    log_in();
    const double alone = load_parts(10);
    sim_broker_clear_log();
    s_meanwhile = log_and_fetch;
    const double together = load_parts(10);
    int size;
    sim_broker_chunk(&size);
    printf("60 parts: %.1f s alone, %.1f s with logs and a crash report\n", alone, together);
    CHECK(together < alone * 1.1 + 0.5 && size > 1000 && logged("of many"));

    /* The report is deleted only after the update. */
    CHECK(has_report());
    sim_restart = stop_for_crash_update_restart;
    order("ota\",\"version\":\"1.1.0\"");
    ANSWERED("accepted");
    sim_run(60);
    CHECK(!"a restart");
}

static void crash_update_restart_tests(void)
{
    static uint8_t image[0x20000];
    char sha256[65], text[200];
    write_report_sum(sha256);
    wait_online(30);
    wait_login(65);
    sim_run(3);
    CHECK(reported("\"firmware\":\"1.1.0\"") && strstr(sim_broker_crash_text(), "info {") && strstr(sim_broker_crash_text(), sha256));
    ANSWERED("\"cmd\":\"ota\",\"ok\":true,\"state\":\"done\"");
    for (int i = 0; i < 3; i++) fetch(sha256, "after", i);

    sim_broker_file_size = read_firmware("1.2.0", image, sizeof image);
    sim_broker_file = image;
    snprintf(text, sizeof text, "{\"sha256\":\"%s\"}", sha256);
    order("ota\",\"version\":\"1.2.0\"");
    ANSWERED("accepted");
    sim_broker_crash("crash/done", text);
    while (sim_broker_last_part < 6) sim_run(0.02);
    CHECK(has_report()); /* the update writes the flash */
    order("stop\"");
    sim_run(1);
    CHECK(!has_report() && sim_mutex_errors == 0 && sim_saves_while_moving == 0);
}

static void stop_for_events_restart(void)
{
    sim_flash_file(CERTIFICATES "/events_flash.bin", true);
    sim_memory_file(CERTIFICATES "/events_memory.bin", true);
    puts("events: all passed");
    fflush(stdout);
    _Exit(0);
}

/* Ends the program with a restart, while events wait. */
static void event_tests(void)
{
    /* The first one is from before the login. */
    wait_online(30);
    CHECK(!sim_broker_events()[0]);
    log_in();
    sim_run(1);
    check_events(1, 1);
    CHECK(events("{\"boot\":1,\"seq\":0,\"event\":\"boot\",\"firmware\":\"") == 1 && events("\"reason\":\"power_on\",\"time\":null}") == 1);

    /* The connection ends between an event and its answer, twice: the event comes again, and the server has it once. */
    CHECK(sim_link_open(NULL));
    sim_broker_cut_events = 2;
    const int logins = sim_broker_logins;
    drive_until_timeout();
    HEARD("\"mode\":\"idle\"");
    for (int i = 0; i < 200 && (sim_broker_logins < logins + 2 || !sim_broker_has_mower()); i++) sim_run(1);
    sim_run(2);
    CHECK(sim_broker_event_copies == 4 && sim_broker_logins == logins + 2 && events("drive_timeout") == 1);
    check_events(1, 2);

    /* The line is dead for a while. */
    sim_broker_answers = false;
    drive_until_timeout();
    command("manual_start\"");
    sim_shaft[0].blocked = true;
    sim_clear();
    steer(0.2, 0, 3);
    HEARD("\"seq\":3,\"event\":\"fault\",\"code\":\"motor_stall\"");
    sim_shaft[0].blocked = false;
    command("clear_fault\"");
    sim_run(60);
    CHECK(events("\"fault\"") == 0);
    sim_broker_answers = true;
    wait_login(65);
    sim_run(3);
    check_events(1, 5);
    CHECK(events("\"event\":\"fault_cleared\"") == 1 && events("The left wheel does not turn") == 1);

    /* The server is offline: the broker would take an event, and nobody would read it. */
    sim_broker_server = false;
    sim_run(1);
    drive_until_timeout();
    sim_run(3);
    check_events(1, 5);
    sim_broker_server = true;
    sim_run(1);
    check_events(1, 6);

    /* The first good fix is no event, and a short loss is none. */
    sim_gnss_kind = "NARROW_INT";
    sim_run(3);
    sim_gnss_kind = "NARROW_FLOAT";
    sim_run(0.7);
    sim_gnss_kind = "NARROW_INT";
    sim_run(3);
    check_events(1, 6);
    sim_gnss_kind = "NARROW_FLOAT";
    sim_run(3);
    CHECK(events("\"event\":\"fix_lost\",\"fix\":\"rtk_float\"") == 1);
    sim_gnss_connected = false;
    sim_run(5);
    sim_gnss_connected = true;
    sim_gnss_restart();
    sim_gnss_kind = "NARROW_INT";
    sim_run(6);
    CHECK(events("\"event\":\"fix_regained\",\"fix\":\"rtk_fixed\"") == 1);
    check_events(1, 8);

    /* Two events wait at the restart. The broker has the first of them already, and the mower does not know it. */
    sim_run(1);
    sim_broker_cut_events = 1;
    drive_until_timeout();
    CHECK(sim_broker_event_copies == 11);
    sim_broker_answers = false;
    drive_until_timeout();
    ESP_LOGE("test", "the last line before the end");
    sim_restart = stop_for_events_restart;
    command("restart\"");
    sim_run(3);
    CHECK(!"a restart");
}

static void event_restart_tests(void)
{
    wait_online(30);
    wait_login(65);
    sim_run(2);
    CHECK(events("{\"boot\":1,\"seq\":8,\"event\":\"drive_timeout\"") == 1 && events("{\"boot\":1,\"seq\":9,\"event\":\"drive_timeout\"") == 1);
    CHECK(events("\"boot\":1,") == 2 && events("\"boot\":2,") == 1);
    check_events(2, 1);
    LOGGED("the last line before the end");
    CHECK(strncmp(sim_broker_log(), "{\"boot\":1,\"index\":", 18) == 0);
    CHECK(strstr(sim_broker_events(), "\"seq\":9,") < strstr(sim_broker_events(), "\"boot\":2,"));
    CHECK(sim_mutex_errors == 0);
}

static void place_tests(void)
{
    sim_gnss_drives = true;
    sim_gnss_kind = "NARROW_INT";
    sim_gnss_speed_deviation = 0.02;
    CHECK(sim_link_open(NULL));
    command("geometry\"");
    HEARD("\"result\":{\"outline\":[[-0.15,0.1375],[-0.15,-0.1375],[0.205,-0.1375],[0.2675,-0.2],[0.3675,-0.2],[0.43,-0.1375],[0.43,0.1375],[0.3675,0.2],"
          "[0.2675,0.2],[0.205,0.1375]],\"wheels\":{\"track_width\":0.375,\"diameter\":0.3,\"width\":0.05},\"antenna\":[0.18,0],"
          "\"blades\":[{\"centre\":[0.18,0],\"diameter\":0.22}],\"cut_width\":0.22}");
    type("settings", 0.5);
    CHECK(!said("track_width") && !said("wheel_diameter"));

    /* Before it moves: the place of the antenna, and the accuracy says it. A turn on the spot does not tell where the front is. */
    command("manual_start\"");
    sim_run(0.5);
    CHECK(isnan(seen("position.heading")));
    CHECK_NEAR(away(), 0.18, 0.002);
    CHECK_NEAR(seen("gnss.accuracy"), hypot(0.05, 0.18), 0.001);
    steer(0, 1, 3);
    sim_run(1);
    CHECK(isnan(seen("position.heading")));

    go(0.4, 0, 3, 3);
    CHECK_NEAR(seen("gnss.accuracy"), 0.05, 0.001);
    CHECK(go(0, 1.5, 6, 3) < 0.03 && go(0, -2.5, 6, 3) < 0.03); /* more than one whole turn, and the place stays */
    go(0.3, 0.5, 4, 5);
    go(-0.3, 0, 3, 5);
    go(-0.3, -0.4, 4, 5);
    for (int i = 0; i < 5; i++) { /* from one way to the other, without a pause */
        steer(0, 2, 0.6);
        steer(0.4, 0, 0.6);
        steer(0, -2, 0.6);
        steer(-0.4, 0, 0.6);
    }
    go(0.4, 0.8, 3, 5);

    /* The place is not known, and the wheels keep the heading for later. */
    sim_gnss_kind = NULL;
    sim_clear();
    steer(0, 1, 1);
    CHECK(isnan(seen("position.heading")) && isnan(seen("position.lat")));
    sim_gnss_kind = "NARROW_INT";
    go(0, 1, 1, 5);
    CHECK(sim_mutex_errors == 0);
}

static void end_at_restart(void)
{
    CHECK(storage_settings_get(SETTING_LIMIT_MANUAL) == 0.55f && sim_saves_while_moving == 0);
    printf("restart from %s: all passed\n", s_restarted_by);
    fflush(stdout);
    _Exit(0);
}

/* The mower answers, waits until everything stands and the limits are stored, and restarts. Ends the program. */
static void restart_command_tests(const char *side)
{
    const bool from_server = strcmp(side, "server") == 0;
    s_restarted_by = side;
    wait_online(30);
    log_in();
    CHECK(sim_link_open(NULL));
    type("run steps", 0.5);
    if (from_server) order("restart\"");
    else command("restart\"");
    if (from_server) ANSWERED("A test over USB runs");
    else HEARD("A test over USB runs");
    type("stop", 4);
    if (from_server) order("restart\"");
    else command("restart\"");
    if (from_server) ANSWERED("\"cmd\":\"restart\",\"ok\":true,\"state\":\"done\"");
    else HEARD("\"cmd\":\"restart\",\"ok\":true,\"state\":\"done\"");
    sim_restart = end_at_restart;
    /* A person starts to drive in this second. */
    command("speed_limit\",\"limits\":{\"manual\":0.55}");
    command("manual_start\"");
    steer(0.2, 0, 0.5);
    CHECK(sim_shaft[0].speed > 1);
    steer(0.2, 0, 2);
    CHECK(!"a restart");
}

static void server_tests(void)
{
    wait_online(30);
    sim_run(0.2);
    type("status", 0.1);
    SAID("server: offline for ");
    SAID("no login certificate");
    CHECK(sim_broker_logins == 0);

    log_in();
    CHECK(strcmp(sim_broker_name(), "mower-01") == 0 && strcmp(sim_broker_status(), "online") == 0);
    CHECK(sim_broker_states == 1 && reported("\"protocol\":\"0.7\"") && reported("\"boot\":1") && reported("\"mode\":\"idle\""));
    type("status", 0.1);
    SAID("server: online for ");
    sim_clear();

    /* A change of the state goes to the server too, and nothing else does. */
    CHECK(sim_link_open(NULL));
    command("manual_start\"");
    steer(0.2, 0, 1);
    CHECK(sim_broker_states == 2 && reported("\"mode\":\"manual\"") && reported("\"control\":\"link\""));

    /* The server restarts within milliseconds, twice: each one is a new link. */
    sim_broker_restarts = 1;
    steer(0.2, 0, 0.5);
    CHECK(sim_broker_states == 3);
    sim_broker_server = false;
    steer(0.2, 0, 0.5);
    sim_broker_server = true;
    steer(0.2, 0, 0.5);
    CHECK(sim_broker_states == 4 && !said("lost"));

    /* The line is dead while a person drives: no gap in the driving, also while the mower writes to the dead line. */
    sim_clear();
    sim_internet_dead = true;
    steer(0.2, 0, 2);
    command("blade\",\"on\":true,\"rpm\":1000");
    for (int i = 0; i < 40; i++) {
        steer(0.2, 0, 1);
        CHECK(sim_shaft[0].speed > 1 && !heard("drive_timeout"));
    }
    CHECK(!sim_broker_has_mower() && strcmp(sim_broker_status(), "offline") == 0);
    sim_link_leave();
    SAID("lost");
    sim_internet_dead = false;
    wait_online(200);
    wait_login(5);
    sim_run(0.5);
    CHECK(strcmp(sim_broker_status(), "online") == 0 && reported("\"mode\":\"idle\""));

    /* Less than 10 s without the server is no lost link, more is one. */
    sim_clear();
    sim_broker_server = false;
    sim_run(9);
    CHECK(!said("lost"));
    sim_run(2);
    SAID("lost");
    type("status", 0.1);
    SAID("the server is offline");
    sim_broker_server = true;
    const int states = sim_broker_states;
    sim_run(0.5);
    CHECK(sim_broker_states == states + 1);

    /* A broker with a wrong certificate, and one that does not answer: no refusals. */
    sim_broker_false = true;
    sim_broker_kick = true;
    sim_run(200);
    CHECK(!sim_broker_has_mower());
    type("status", 0.1);
    SAID("the server does not answer");
    sim_broker_false = false;
    sim_broker_answers = false;
    sim_run(200);
    sim_broker_answers = true;
    SHOWS("Done");
    wait_login(85);

    /* A second mower with the same name: the waiting times grow to 60 s. */
    sim_run(130);
    int logins = sim_broker_logins;
    for (int i = 0; i < 3000; i++) {
        if (sim_broker_has_mower()) sim_broker_kick = true;
        sim_run(0.1);
    }
    CHECK(sim_broker_logins - logins >= 7 && sim_broker_logins - logins <= 10);
    wait_login(65);
    sim_run(130); /* a connection that stays makes the next wait short */
    sim_broker_kick = true;
    sim_run(0.2);
    wait_login(4);

    /* Not enough memory for both connections: the login goes first. */
    sim_free_memory = 112000;
    sim_broker_kick = true;
    sim_run(10);
    CHECK(!sim_broker_has_mower() && !sim_link_open(NULL));
    type("status", 0.1);
    SAID("not enough memory");
    sim_free_memory = 113000;
    CHECK(!sim_link_open(NULL));
    wait_login(65);
    sim_run(0.2);
    CHECK(sim_link_open(NULL));
    sim_link_leave();
    sim_free_memory = 200000;

    CHECK(!said("mower-01"));
    check_log();
    CHECK(sim_mutex_errors == 0);
}

/* After a restart, the keys and the certificates of the test before are there. */
static void restart_tests(void)
{
    storage_caster_t c;
    CHECK(storage_caster_get(&c) && c.port == 2101 && strcmp(c.host, "caster.example") == 0 && strcmp(c.password, "p") == 0);
    expect_login("mower", 2087901296);
    wait_online(30);
    watch(30);
    SHOWS("This is mower-01.");
    CHECK(sim_server_asks == 0);
}

static void gateway_tests(void)
{
    CHECK(gateway_link_start_init(1, 1) == ESP_OK && gateway_link_version_init() == ESP_OK && gateway_link_power_init() == ESP_OK);
    CHECK(gateway_link_power_key_init() == ESP_OK && gateway_link_radio_init() == ESP_OK && gateway_link_data_init() == ESP_OK && modem_test_init() == ESP_OK);
    type("status", 0.1);
    SAID("gateway board: rmx-mower-gateway,1.0.0,14d02ee, modem: on");

    /* A new firmware on the gateway board, after its restart */
    const int damaged = sim_gateway_damaged;
    sim_gateway_version = "rmx-mower-gateway,1.0.1,abcdef0-dirty";
    sim_clear();
    sim_gateway_restart();
    sim_run(0.5);
    SAID("firmware rmx-mower-gateway,1.0.1,abcdef0-dirty");
    CHECK(sim_gateway_damaged == damaged);

    /* An old one and a wrong answer: three questions, then unknown. The modem works all the same. */
    const char *const no_version[] = {NULL, "not a version"};
    for (int i = 0; i < 2; i++) {
        sim_gateway_version = no_version[i];
        sim_gateway_questions = 0;
        sim_gateway_restart();
        sim_run(10);
        CHECK(sim_gateway_questions == 3);
        SAID("firmware unknown");
        type("status", 0.1);
        SAID("gateway board: version unknown, modem: on");
    }

    /* A damaged answer is asked for again. */
    sim_gateway_version = "rmx-mower-gateway,1.0.0,14d02ee";
    sim_gateway_restart();
    sim_gateway_damage = 2;
    sim_run(3);
    CHECK(!sim_gateway_damage);
    type("status", 0.1);
    SAID("gateway board: rmx-mower-gateway,1.0.0,14d02ee, modem: on");

    /* The whole test of the modem, with more bytes than the gateway board can keep. */
    type("modem", 60);
    SAID("AT is answered with OK");
    SAID("RESULT modem: PASS, 99200 bytes sent, 99200 came back, 0 wrong");
    CHECK(sim_gateway_pauses >= 8 && sim_gateway_lost == 0 && sim_gateway_damaged == damaged);
    CHECK(!said("too fast"));

    sim_modem_wrong = true;
    type("modem", 20);
    SAID("RESULT modem: FAIL, 12400 bytes sent, 12400 came back, 1 wrong");
    sim_modem_wrong = false;

    /* The modem is off, and its start messages do not end the test. */
    internet_pause_begin();
    for (int i = 0; i < 300 && !internet_pause_ready(); i++) sim_run(0.1);
    sim_modem_on = false;
    sim_gateway_restart();
    sim_run(1);
    type("modem", 80);
    SAID("it is off");
    SAID("RESULT modem: PASS");

    /* Other commands wait, and stop ends the test. */
    type("modem", 1);
    type("run selftest", 1);
    SAID("busy");
    type("stop", 1);
    SAID("stopped");
    sim_clear();
    sim_run(60);
    CHECK(!said("RESULT") && !said("modem:"));

    /* No gateway board */
    sim_gateway_connected = false;
    sim_gateway_restart();
    type("modem", 240);
    SAID("RESULT modem: FAIL");
    CHECK(said("the state of the modem: no answer") && all_off());
    sim_gateway_connected = true;
    sim_gateway_restart();
    wait_online(200);
}

int main(int count, char **arguments)
{
    const char *only = count > 1 ? arguments[1] : "";
    sim_sda_stuck = true;
    if (strcmp(only, "restart") == 0) {
        sim_flash_file(CERTIFICATES "/flash.bin", false);
    } else if (strcmp(only, "events_restart") == 0) {
        sim_flash_file(CERTIFICATES "/events_flash.bin", false);
        sim_memory_file(CERTIFICATES "/events_memory.bin", false);
    } else if (strcmp(only, "crash_update_restart") == 0) {
        sim_restart_file = CERTIFICATES "/crash_update_flash.bin";
        sim_firmware_start();
    } else if (!only[0] || strcmp(only, "internet") == 0 || strcmp(only, "place") == 0) { /* the others start without a certificate */
        char *old = read_certificate("mower");
        sim_store_old_certificate(old);
        free(old);
    }
    if (strcmp(only, "corrections") == 0) sim_gnss_kind = NULL;
    if (strncmp(only, "crash", 5) == 0) sim_report_write(REPORT, NULL);
    if (strcmp(only, "crash_damaged") == 0) sim_report[5000] ^= 1;
    if (strcmp(only, "crash_update_restart") == 0) {
        memset(sim_report, 0, REPORT);
        FILE *file = fopen(CERTIFICATES "/crash_update_report.bin", "rb");
        CHECK(file && fread(sim_report, REPORT, 1, file) == 1);
        fclose(file);
    }
    if (strcmp(only, "motors") == 0) { /* a stored speed below the limit: the start value counts */
        nvs_handle_t nvs;
        const float slow = 50;
        uint32_t bits;
        memcpy(&bits, &slow, sizeof bits);
        CHECK(nvs_open_from_partition("nvs", "settings", NVS_READWRITE, &nvs) == ESP_OK && nvs_set_u32(nvs, "bus_khz", bits) == ESP_OK);
    }
    sim_boot();
    sim_run(1);
    SAID("motor side ready");
    SAID("Type help");
    CHECK(sim_bus_speed == 100000);
    CHECK(all_off());

    /* A second init changes nothing. */
    CHECK(motion_start_init(1, 1) == ESP_OK && motion_init() == ESP_OK && motion_duty_init() == ESP_OK && drive_test_init(1, 1) == ESP_OK && battery_init() == ESP_OK);
    CHECK(storage_settings_init() == ESP_OK && storage_edit_init() == ESP_OK && storage_list_init() == ESP_OK && storage_log_init() == ESP_OK);

    CHECK(control_start_init(1, 1, 1, 1) == ESP_OK && control_init() == ESP_OK && control_local_init() == ESP_OK && battery_last_init() == ESP_OK);
    CHECK(storage_boot_init() == ESP_OK && storage_boot_count() == (strcmp(only, "events_restart") == 0 || strcmp(only, "crash_update_restart") == 0 ? 2 : 1));
    CHECK(storage_password_init() == ESP_OK && storage_password_edit_init() == ESP_OK && storage_certificate_init() == ESP_OK);
    CHECK(certificate_init() == ESP_OK && certificate_edit_init() == ESP_OK && certificate_name_init() == ESP_OK && certificate_text_init() == ESP_OK);
    CHECK(certificate_new_init() == ESP_OK && storage_identity_init() == ESP_OK && control_borrow_init() == ESP_OK);
    CHECK(corrections_start_init(1, 1) == ESP_OK && corrections_init() == ESP_OK && gnss_gga_init() == ESP_OK && gnss_correction_init() == ESP_OK);
    CHECK(enrollment_start_init(1, 1) == ESP_OK && enrollment_page_init() == ESP_OK && enrollment_login_init() == ESP_OK);
    CHECK(control_receive_init() == ESP_OK && certificate_login_init() == ESP_OK && server_link_start_init(1, 1, 1, 1) == ESP_OK && server_link_init() == ESP_OK);

    if (strcmp(only, "crash_update_restart") == 0) { /* the rest is for a first start */
        crash_update_restart_tests();
        printf("%s: all passed\n", only);
        fflush(stdout);
        _Exit(0);
    }

    /* The network opens only with a stored password, and the password is never shown. */
    SAID("no Wi-Fi network");
    type("status", 0.1);
    SAID("time: not known");
    CHECK(direct_link_init(1, 1) == ESP_ERR_NOT_FOUND && !sim_wifi_name[0]);
    type("wifi short", 1);
    SAID("12 to 63 characters");
    type("wifi two words-are-wrong", 1);
    SAID("not understood");
    CHECK(!said("words"));
    type("wifi a-test-password", 1);
    SAID("saved");
    sim_wifi_broken = true;
    CHECK(direct_link_init(1, 1) != ESP_OK && !sim_wifi_name[0]);
    sim_wifi_broken = false;
    CHECK(direct_link_init(1, 1) == ESP_OK && direct_link_init(1, 1) == ESP_OK);
    CHECK(strcmp(sim_wifi_name, "mower") == 0 && strcmp(sim_wifi_password, "a-test-password") == 0);
    CHECK(!said("a-test-password"));
    /* Nobody on the internet reaches the servers of the mower. */
    CHECK(strcmp(sim_link_network, "ap1") == 0 && strcmp(sim_names_network, "ap1") == 0);

    type("log", 1);
    SAID("no record");
    type("status", 1);
    SAID("motor side: ready, fault: none");
    SAID("battery 12.7");

    if (only[0]) { /* takes long, so it runs beside the others */
        if (strcmp(only, "internet") == 0) internet_tests();
        else if (strcmp(only, "first_code") == 0) first_code_tests();
        else if (strcmp(only, "motors") == 0) motor_tests();
        else if (strcmp(only, "bus") == 0) bus_tests();
        else if (strcmp(only, "lost_answer") == 0) lost_answer_tests();
        else if (strcmp(only, "enrollment") == 0) enrollment_tests();
        else if (strcmp(only, "server") == 0) server_tests();
        else if (strcmp(only, "server_commands") == 0) server_command_tests();
        else if (strcmp(only, "server_update") == 0) server_update_tests();
        else if (strcmp(only, "update_corrections") == 0) update_corrections_tests();
        else if (strcmp(only, "ntrip_settings") == 0) ntrip_settings_tests();
        else if (strcmp(only, "corrections") == 0) corrections_tests();
        else if (strcmp(only, "corrections_log") == 0) corrections_log_tests();
        else if (strcmp(only, "corrections_pauses") == 0) corrections_pause_tests();
        else if (strcmp(only, "same_commands") == 0) same_command_tests();
        else if (strcmp(only, "server_drive") == 0) server_drive_tests();
        else if (strcmp(only, "connection_memory") == 0) connection_memory_tests();
        else if (strcmp(only, "condition") == 0) condition_tests();
        else if (strcmp(only, "measurements") == 0) measurement_tests();
        else if (strcmp(only, "place") == 0) place_tests();
        else if (strcmp(only, "streams") == 0) stream_tests();
        else if (strcmp(only, "logs") == 0) log_tests();
        else if (strcmp(only, "events") == 0) event_tests();
        else if (strcmp(only, "crash") == 0) crash_tests();
        else if (strcmp(only, "crash_damaged") == 0) damaged_crash_tests();
        else if (strcmp(only, "crash_update") == 0) crash_update_tests();
        else if (strcmp(only, "events_restart") == 0) event_restart_tests();
        else if (strcmp(only, "restart_command") == 0) restart_command_tests(arguments[2]);
        else restart_tests();
        printf("%s: all passed\n", only);
        fflush(stdout);
        _Exit(0);
    }
    gnss_tests();
    CHECK(internet_start_init(1, 1, 1, 1) == ESP_OK);
    wait_online(30);
    gateway_tests();
    certificate_tests();
    link_tests();
    link_certificate_tests();
    position_report_tests();

    /* Each motor alone, in the direction of its sign, with the duty that was asked for. */
    const struct { const char *line; int shaft; double sign; } one[] = {
        {"duty 40 0 0 2", 0, 1}, {"duty -40 0 0 2", 0, -1}, {"duty 0 40 0 2", 1, 1},
        {"duty 0 -40 0 2", 1, -1}, {"duty 0 0 40 2", 2, 1}, {"duty 0 0 -40 2", 2, -1}};
    for (int i = 0; i < 6; i++) {
        type(one[i].line, 2);
        for (int s = 0; s < 3; s++) CHECK_NEAR(sim_power(s), s == one[i].shaft ? one[i].sign * 40 : 0, 0.1);
        CHECK(sim_shaft[one[i].shaft].speed * one[i].sign > 5);
        sim_run(4);
        SAID("PASS");
        CHECK(all_off());
    }

    run_all_sequences();

    /* The longest record comes back whole. */
    type("run benchmark_blade", 113);
    type("log", 20);
    SAID("# LOG benchmark_blade");
    SAID("# step 36:");
    SAID("# set wheel_ratio=66");
    SAID("turns_left,turns_right,turns_blade");
    FILE *file = fopen("record.csv", "w"); /* for tools/mower_test.py */
    CHECK(file);
    fputs(sim_output(), file);
    fclose(file);
    SAID("# END");
    CHECK(!said("NOT DONE"));

    /* Forward speed in m/s. */
    type("set wheel_ratio 50", 1);
    type("drive 0.4 0 0 3", 3);
    CHECK_NEAR(sim_shaft[0].speed, 0.4 / (3.14159 * 0.30) * 50, 0.5);
    CHECK_NEAR(sim_shaft[1].speed, sim_shaft[0].speed, 0.5);
    sim_run(4);
    type("drive 0 0.5 0 2", 2);
    CHECK(sim_shaft[0].speed < -1 && sim_shaft[1].speed > 1); /* positive turns left */
    sim_run(4);

    type("drive 0 0 1500 5", 4.5);
    BLADE_AT(1500);
    sim_run(4);

    /* Each direction has its own full speed. Without feedback, the duty shows which one is used. */
    const double turns = 0.4 / (3.14159 * 0.30) * 50;
    type("set kp 0", 0.5);
    type("set ki 0", 0.5);
    type("set full_left 100", 0.5);
    type("set back_left 50", 0.5);
    type("drive 0.4 0 0 2", 2);
    CHECK_NEAR(sim_power(0), 5 + 95 * turns / 100, 0.5);
    sim_run(4);
    type("drive -0.4 0 0 2", 2);
    CHECK_NEAR(sim_power(0), -(5 + 95 * turns / 50), 0.5);
    sim_run(4);

    /* Stop */
    type("run long", 3);
    CHECK(sim_power(0) == 100);
    type("stop", 0.05);
    CHECK(all_off());
    sim_run(1);
    SAID("RESULT long: FAIL (stopped)");

    /* A typed command during a run does not start anything else. */
    type("run long", 2);
    type("set kp 1", 0.2);
    SAID("busy");
    type("stop", 1);

    /* Stalls */
    const char *const stall[] = {"motor_stall: left", "motor_stall: right", "blade_stall"};
    for (int s = 0; s < 3; s++) {
        sim_shaft[s].blocked = true;
        type("duty 60 60 60 5", 3);
        SAID(stall[s]);
        SAID("FAIL");
        CHECK(all_off());
        sim_shaft[s].blocked = false;
    }
    type("run selftest", 22);
    SAID("RESULT selftest: PASS");

    /* The I2C bus fails during a run, and comes back. */
    type("run long", 3);
    sim_bus_broken = true;
    sim_run(1.1);
    CHECK(all_off());
    sim_run(2);
    SAID("(i2c)");
    type("run steps", 2);
    SAID("does not answer");
    CHECK(all_off());
    sim_bus_broken = false;
    sim_run(2);
    CHECK(all_off());
    type("run selftest", 22);
    SAID("RESULT selftest: PASS");

    /* A device holds the bus during a run. The motors start again with the ramp. */
    type("run long", 2);
    sim_sda_stuck = true;
    sim_run(0.05);
    CHECK(sim_power(0) < 20);
    sim_run(2);
    CHECK(sim_power(0) == 100 && !said("(i2c)"));
    type("stop", 1);
    /* One disturbed write does not end a run. */
    type("duty 50 50 0 2", 1.5);
    sim_disturbed_writes = 1;
    sim_run(4);
    SAID("PASS");

    /* The PWM board loses its power while the mower stands. One run stalls, the next one works again. */
    sim_pwm_lost_power = true;
    type("duty 50 50 0 2", 6);
    SAID("motor_stall");
    CHECK(all_off());
    type("duty 50 50 0 2", 6);
    SAID("PASS");

    /* Button: without a selected sequence it starts nothing. */
    sim_clear();
    sim_button = true;
    sim_run(1.5);
    sim_button = false;
    sim_run(8);
    CHECK(all_off() && !said("starts in"));
    type("button spin", 1);
    sim_clear();
    sim_button = true;
    sim_run(1.5);
    sim_button = false;
    sim_run(4);
    SAID("spin starts in 5 s");
    CHECK(all_off());
    sim_run(3);
    CHECK(sim_shaft[0].speed < -10 && sim_shaft[1].speed > 10);
    sim_button = true; /* stops, and a long hold does not start the next run */
    sim_run(1.5);
    SAID("stopped");
    CHECK(all_off());
    sim_clear();
    sim_button = false;
    sim_run(8);
    CHECK(all_off() && !said("starts in"));
    sim_button = true; /* a serial port that holds the pin low */
    sim_run(10);
    sim_button = false;
    sim_run(8);
    CHECK(all_off() && !said("starts in"));

    /* Settings */
    type("set kp 99", 1);
    SAID("out of range");
    type("set nothing 1", 1);
    SAID("no setting");

    /* An empty battery blocks nothing: no fault, and a run starts. */
    sim_battery_volts = 11.0;
    sim_clear();
    sim_run(180);
    CHECK(!heard("battery_low") && !heard("\"mode\":\"fault\""));
    type("status", 1);
    SAID("level 0 %");
    type("run selftest", 22);
    SAID("PASS");

    CHECK(sim_saves_while_moving == 0);
    CHECK(sim_mutex_errors == 0);
    puts("firmware: all passed");
    fflush(stdout);
    _Exit(0); /* the firmware's tasks never end */
}
