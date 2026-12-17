#include <math.h>
#include <stddef.h>
#include "test_sequence.h"

#define STOPPED 1.0f     /* turns per second */
#define MUST_TURN 1.0f   /* turns per second */
#define SPEED_ERROR 0.1f /* part of the target */

#define WHEELS(l, r, ms) {TEST_STEP_DUTY, l, r, 0, ms}
#define BLADE(duty, ms) {TEST_STEP_DUTY, 0, 0, duty, ms}
#define ALL(l, r, blade, ms) {TEST_STEP_DUTY, l, r, blade, ms}
#define GO(forward, turn, ms) {TEST_STEP_SPEED, forward, turn, 0, ms}
#define HOLD(rpm, ms) {TEST_STEP_SPEED, 0, 0, rpm, ms}
#define OFF WHEELS(0, 0, 2000)

static const test_step_t s_selftest[] = {
    WHEELS(20, 0, 1000), OFF, WHEELS(-20, 0, 1000), OFF, WHEELS(0, 20, 1000), OFF, WHEELS(0, -20, 1000), OFF,
    BLADE(20, 1000), OFF, BLADE(-20, 1000), OFF};
static const test_step_t s_steps[] = {
    WHEELS(15, 15, 2000), WHEELS(25, 25, 2000), WHEELS(50, 50, 2000), WHEELS(75, 75, 2000), WHEELS(100, 100, 3000), OFF,
    WHEELS(-15, -15, 2000), WHEELS(-25, -25, 2000), WHEELS(-50, -50, 2000), WHEELS(-75, -75, 2000), WHEELS(-100, -100, 3000), OFF};
static const test_step_t s_accel[] = {
    WHEELS(100, 100, 2000), OFF, WHEELS(100, 100, 2000), OFF, WHEELS(-100, -100, 2000), OFF, WHEELS(-100, -100, 2000), OFF};
static const test_step_t s_reverse[] = {
    WHEELS(100, 100, 2000), WHEELS(-100, -100, 2000), WHEELS(100, 100, 2000), WHEELS(-100, -100, 2000), OFF};
static const test_step_t s_spin[] = {WHEELS(-100, 100, 3000), OFF, WHEELS(100, -100, 3000), OFF};
static const test_step_t s_long[] = {WHEELS(100, 100, 0), OFF};
static const test_step_t s_blade[] = {
    BLADE(25, 2000), BLADE(50, 2000), BLADE(75, 2000), BLADE(100, 4000), BLADE(0, 4000),
    BLADE(-25, 2000), BLADE(-50, 2000), BLADE(-75, 2000), BLADE(-100, 4000), BLADE(0, 4000)};
static const test_step_t s_all[] = {
    BLADE(100, 3000), ALL(50, 50, 100, 3000), ALL(100, 100, 100, 10000), ALL(-100, -100, 100, 5000),
    ALL(-100, 100, 100, 3000), BLADE(0, 4000)};
static const test_step_t s_speed[] = {
    GO(10, 0, 3000), GO(20, 0, 3000), GO(40, 0, 3000), GO(60, 0, 3000), GO(80, 0, 3000), OFF,
    GO(-20, 0, 3000), GO(-60, 0, 3000), OFF, GO(0, 30, 3000), GO(0, -30, 3000), OFF};
static const test_step_t s_ground[] = {
    GO(30, 0, 4000), OFF, GO(-30, 0, 4000), OFF, GO(0, 20, 3000), OFF, GO(0, -20, 3000), OFF};
static const test_step_t s_ground_full[] = {WHEELS(100, 100, 4000), OFF, WHEELS(-100, -100, 4000), OFF};

#define BOTH(duty) WHEELS(duty, duty, 2000)
#define CUT(duty) BLADE(duty, 3000)
static const test_step_t s_benchmark[] = {
    BOTH(10), BOTH(15), BOTH(20), BOTH(25), BOTH(30), BOTH(35), BOTH(40), BOTH(45), BOTH(50), BOTH(55),
    BOTH(60), BOTH(65), BOTH(70), BOTH(75), BOTH(80), BOTH(85), BOTH(90), BOTH(95), BOTH(100), OFF,
    BOTH(-10), BOTH(-15), BOTH(-20), BOTH(-25), BOTH(-30), BOTH(-35), BOTH(-40), BOTH(-45), BOTH(-50), BOTH(-55),
    BOTH(-60), BOTH(-65), BOTH(-70), BOTH(-75), BOTH(-80), BOTH(-85), BOTH(-90), BOTH(-95), BOTH(-100), OFF};
static const test_step_t s_benchmark_blade[] = {
    CUT(20), CUT(25), CUT(30), CUT(35), CUT(40), CUT(45), CUT(50), CUT(55), CUT(60), CUT(65), CUT(70), CUT(75),
    CUT(80), CUT(85), CUT(90), CUT(95), CUT(100), BLADE(0, 4000),
    CUT(-20), CUT(-25), CUT(-30), CUT(-35), CUT(-40), CUT(-45), CUT(-50), CUT(-55), CUT(-60), CUT(-65), CUT(-70), CUT(-75),
    CUT(-80), CUT(-85), CUT(-90), CUT(-95), CUT(-100), BLADE(0, 4000)};
static const test_step_t s_blade_speed[] = {
    HOLD(1000, 6000), HOLD(2000, 6000), HOLD(2800, 6000), HOLD(1000, 6000), HOLD(0, 4000)};

#define SEQUENCE(name, about) {#name, about, s_##name, sizeof s_##name / sizeof *s_##name}
static const test_sequence_t s_sequences[] = {
    SEQUENCE(ground, "ground: 4 s forward, 4 s back, two slow turns, speed control"),
    SEQUENCE(ground_full, "ground: 4 s forward and 4 s back at full power"),
    SEQUENCE(selftest, "each motor for 1 s in both directions, 20 % duty"),
    SEQUENCE(steps, "wheels: duty steps up to 100 %, both directions"),
    SEQUENCE(accel, "wheels: from 0 to 100 % and stop, both directions"),
    SEQUENCE(reverse, "wheels: 100 % forward to 100 % backward"),
    SEQUENCE(spin, "wheels: turn on the spot at 100 %, both directions"),
    SEQUENCE(long, "wheels: 100 % for the time in the setting long_run"),
    SEQUENCE(blade, "blade: duty steps up to 100 %, both directions"),
    SEQUENCE(all, "wheels and blade at 100 % together"),
    SEQUENCE(speed, "wheels: speed control from 10 to 80 % of the top speed"),
    SEQUENCE(benchmark, "wheels: 10 to 100 % in steps of 5 %, both directions, data for charts"),
    SEQUENCE(benchmark_blade, "blade: 20 to 100 % in steps of 5 %, both directions, data for charts"),
    SEQUENCE(blade_speed, "blade: speed control at 1000, 2000, 2800 and again 1000 RPM"),
};

const test_sequence_t *test_sequence_get(unsigned index)
{
    return index < sizeof s_sequences / sizeof *s_sequences ? &s_sequences[index] : NULL;
}

bool test_sequence_judge(float duty, float target, float mean, float end)
{
    if (target != 0) return fabsf(mean - target) <= fmaxf(STOPPED, SPEED_ERROR * fabsf(target));
    if (duty == 0) return fabsf(end) < STOPPED;
    return (duty > 0 ? mean : -mean) >= MUST_TURN;
}
