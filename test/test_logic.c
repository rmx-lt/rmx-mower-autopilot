#include <math.h>
#include <string.h>
#include "battery_level.h"
#include "check.h"
#include "motor_guard.h"
#include "shaft_motion.h"
#include "test_command.h"
#include "test_sequence.h"
#include "wheel_control.h"

/* Turns a shaft at a speed that changes evenly, and samples its angle every dt. */
static void turn(shaft_motion_t *s, double *turns, double from, double to, double seconds, double dt, int64_t *t)
{
    for (double done = 0; done < seconds; done += dt) {
        *turns += (from + (to - from) * done / seconds) * dt;
        *t += (int64_t)(dt * 1e6);
        shaft_motion_update(s, (int)floor(*turns * 4096) & 4095, *t);
    }
}

static void shaft_tests(void)
{
    const double periods[] = {0.003, 0.0065}; /* the usual cycle, and one with more than half a turn per sample */
    for (int p = 0; p < 2; p++) {
        shaft_motion_t s;
        shaft_motion_reset(&s);
        double turns = 0;
        int64_t t = 1000;
        shaft_motion_update(&s, 0, t);
        turn(&s, &turns, 0, 140, 0.3, periods[p], &t);
        turn(&s, &turns, 140, 140, 1, periods[p], &t);
        CHECK_NEAR(s.speed, 140, 1);
        turn(&s, &turns, 140, -140, 0.6, periods[p], &t);
        turn(&s, &turns, -140, -140, 1, periods[p], &t);
        CHECK_NEAR(s.speed, -140, 1);
        turn(&s, &turns, -140, 0, 0.3, periods[p], &t);
        turn(&s, &turns, 0, 0, 0.3, periods[p], &t);
        CHECK_NEAR(s.speed, 0, 0.1);
        CHECK_NEAR(s.turns, turns, 0.01);
    }
    /* The first sample is the start, not a movement. */
    shaft_motion_t s;
    shaft_motion_reset(&s);
    shaft_motion_update(&s, 3000, 5000);
    CHECK(s.turns == 0 && s.speed == 0);
    shaft_motion_update(&s, 3000, 5000); /* the same time twice */
    CHECK(s.turns == 0 && s.speed == 0);
}

static void mix_tests(void)
{
    const wheel_control_size_t size = {.wheel_diameter = 1 / 3.14159265f, .track_width = 0.5f, .wheel_ratio = 10}; /* 1 m a turn */
    float l, r;
    wheel_control_mix(&size, 1, 0, &l, &r);
    CHECK_NEAR(l, 10, 0.001);
    CHECK_NEAR(r, 10, 0.001);
    wheel_control_mix(&size, 0, 2, &l, &r); /* to the left: the right wheel goes forward */
    CHECK_NEAR(l, -5, 0.001);
    CHECK_NEAR(r, 5, 0.001);
}

static void control_tests(void)
{
    const wheel_control_gains_t gains = {.full_speed = 100, .deadband = 5, .kp = 0.3f, .ki = 1.5f};
    /* A motor that is weaker than the settings say, with a load that comes later. */
    for (int sign = -1; sign <= 1; sign += 2) {
        float integral = 0, speed = 0, load = 0;
        for (int i = 0; i < 2000; i++) {
            if (i == 1000) {
                CHECK_NEAR(speed, sign * 40, 1);
                load = 15;
            }
            const float duty = wheel_control_step(&gains, &integral, sign * 40, speed, 0.003f);
            const float power = fmaxf(0, fabsf(duty) - 10 - load) / 90 * 80;
            speed += (copysignf(power, duty) - speed) * 0.003f / 0.15f;
        }
        CHECK_NEAR(speed, sign * 40, 1);
    }
    /* Out of reach: the duty stays at the limit, and the integral does not grow. */
    float integral = 0;
    for (int i = 0; i < 1000; i++) CHECK_NEAR(wheel_control_step(&gains, &integral, 100, 50, 0.003f), 100, 0.001);
    CHECK_NEAR(integral, 0, 1);
    CHECK(wheel_control_step(&gains, &integral, 0, 50, 0.003f) == 0 && integral == 0);
    CHECK(wheel_control_step(&gains, &integral, 10, 100, 0.003f) >= 0); /* never drives against the target */
}

static void guard_tests(void)
{
    CHECK(motor_guard_ramp(0, 100, 3) == 3);
    CHECK(motor_guard_ramp(2, -100, 3) == -1);
    CHECK(motor_guard_ramp(99, 100, 3) == 100);
    float blocked = 0;
    int cycles = 1;
    while (!motor_guard_stalled(&blocked, -50, 0, 0.01f, 30, 0.7f)) cycles++;
    CHECK_NEAR(cycles, 70, 1);
    CHECK(!motor_guard_stalled(&blocked, -50, -3, 0.01f, 30, 0.7f) && blocked == 0);
    for (int i = 0; i < 1000; i++) CHECK(!motor_guard_stalled(&blocked, 20, 0, 0.01f, 30, 0.7f));
}

static void battery_tests(void)
{
    battery_level_t b;
    battery_level_start(&b, 80);
    battery_level_update(&b, 12.2f, false, 1);
    CHECK(b.level == 80); /* not at rest long enough */
    for (int i = 0; i < 200; i++) battery_level_update(&b, 12.2f, false, 1);
    CHECK_NEAR(b.level, 50, 0.5);
    for (int i = 0; i < 600; i++) battery_level_update(&b, 10.5f, true, 1);
    CHECK_NEAR(b.level, 50, 0.5); /* the drop under load does not count */
    for (int i = 0; i < 200; i++) battery_level_update(&b, 0.1f, false, 1);
    CHECK_NEAR(b.level, 50, 0.5); /* no battery connected */
    for (int i = 0; i < 400; i++) battery_level_update(&b, 12.9f, false, 1);
    CHECK_NEAR(b.level, 100, 0.01);
}

static void command_tests(void)
{
    test_command_t c = test_command_parse("  duty 100 -50.5 0 3 ");
    CHECK(c.kind == TEST_COMMAND_DUTY && c.value[0] == 100 && c.value[1] == -50.5f && c.value[3] == 3);
    c = test_command_parse("set wheel_diameter 0.27");
    CHECK(c.kind == TEST_COMMAND_SET && strcmp(c.name, "wheel_diameter") == 0 && c.value[0] == 0.27f);
    c = test_command_parse("run steps");
    CHECK(c.kind == TEST_COMMAND_RUN && strcmp(c.name, "steps") == 0);
    c = test_command_parse("wifi 012345678901234567890123456789012345678901234567890123456789012");
    CHECK(c.kind == TEST_COMMAND_WIFI && strlen(c.name) == 63);
    const char *const bad[] = {"", "run", "run steps now", "duty 1 2 3", "duty 1 2 3 x", "duty 1 2 3 nan", "duty 1 2 3 4 5",
                               "set kp", "stopp", "wifi", "wifi two words",
                               "wifi 0123456789012345678901234567890123456789012345678901234567890123"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(test_command_parse(bad[i]).kind == TEST_COMMAND_INVALID);
}

static void sequence_tests(void)
{
    const test_sequence_t *q;
    for (unsigned i = 0; (q = test_sequence_get(i)); i++) {
        CHECK(strlen(q->name) < 16 && q->count > 0 && q->count <= 40);
        const test_step_t *last = &q->steps[q->count - 1];
        CHECK(last->a == 0 && last->b == 0 && last->blade == 0); /* ends with all motors off */
    }
    CHECK(test_sequence_judge(50, 0, 20, 20) && !test_sequence_judge(50, 0, -20, -20) && !test_sequence_judge(-50, 0, 0.2f, 0));
    CHECK(test_sequence_judge(0, 0, 20, 0.2f) && !test_sequence_judge(0, 0, 20, 5));
    CHECK(test_sequence_judge(50, 40, 43, 40) && !test_sequence_judge(50, 40, 45, 40) && !test_sequence_judge(50, -40, 40, 40));
}

int main(void)
{
    shaft_tests();
    mix_tests();
    control_tests();
    guard_tests();
    battery_tests();
    command_tests();
    sequence_tests();
    puts("logic: all passed");
}
