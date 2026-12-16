/* The firmware on a simulated mower: typed commands in, shaft movement and console text out. */
#include <math.h>
#include <string.h>
#include "battery.h"
#include "check.h"
#include "direct_link.h"
#include "drive_test.h"
#include "motion.h"
#include "motion_start.h"
#include "sim.h"
#include "storage_edit.h"
#include "storage_list.h"
#include "storage_log.h"
#include "storage_password.h"
#include "storage_password_edit.h"
#include "storage_settings.h"
#include "test_sequence.h"

static bool said(const char *text) { return strstr(sim_output(), text) != NULL; }

#define SAID(text) do { if (!said(text)) { fprintf(stderr, "%s", sim_output()); CHECK(said(text)); } } while (0)

static void type(const char *line, double seconds)
{
    sim_clear();
    sim_type(line);
    sim_run(seconds);
}

static bool all_off(void) { return sim_power(0) == 0 && sim_power(1) == 0 && sim_power(2) == 0; }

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

int main(void)
{
    sim_sda_stuck = true;
    sim_boot();
    sim_run(1);
    SAID("motor side ready");
    SAID("Type help");
    CHECK(sim_bus_speed == 400000);
    CHECK(all_off());

    /* A second init changes nothing. */
    CHECK(motion_start_init(1, 1) == ESP_OK && motion_init() == ESP_OK && drive_test_init(1, 1) == ESP_OK && battery_init() == ESP_OK);
    CHECK(storage_settings_init() == ESP_OK && storage_edit_init() == ESP_OK && storage_list_init() == ESP_OK && storage_log_init() == ESP_OK);

    CHECK(storage_password_init() == ESP_OK && storage_password_edit_init() == ESP_OK);

    /* The network opens only with a stored password, and the password is never shown. */
    SAID("no Wi-Fi network");
    CHECK(direct_link_init() == ESP_ERR_NOT_FOUND && !sim_wifi_name[0]);
    type("wifi short", 1);
    SAID("12 to 63 characters");
    type("wifi two words-are-wrong", 1);
    SAID("not understood");
    CHECK(!said("words"));
    type("wifi a-test-password", 1);
    SAID("saved");
    sim_wifi_broken = true;
    CHECK(direct_link_init() != ESP_OK && !sim_wifi_name[0]);
    sim_wifi_broken = false;
    CHECK(direct_link_init() == ESP_OK && direct_link_init() == ESP_OK);
    CHECK(strcmp(sim_wifi_name, "mower") == 0 && strcmp(sim_wifi_password, "a-test-password") == 0);
    CHECK(!said("a-test-password"));

    type("log", 1);
    SAID("no record");
    type("status", 1);
    SAID("motor side: ready, fault: none");
    SAID("battery 12.7");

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

    /* The record of the last sequence comes back whole. */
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
    sim_run(0.1);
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

    /* A device holds the bus during a run. The next run works again. */
    type("run long", 2);
    sim_sda_stuck = true;
    sim_run(2);
    SAID("(i2c)");
    CHECK(all_off());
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

    /* A battery that is low at rest refuses a run. */
    sim_battery_volts = 12.0;
    sim_run(180);
    type("run steps", 2);
    SAID("battery_low");
    CHECK(all_off());
    type("set battery_crit 10", 1);
    type("run selftest", 22);
    SAID("warning: battery level");
    SAID("PASS");

    CHECK(sim_saves_while_moving == 0);
    puts("firmware: all passed");
    fflush(stdout);
    _Exit(0); /* the firmware's tasks never end */
}
