#include <math.h>
#include <string.h>
#include "axle_position.h"
#include "battery_level.h"
#include "bridge_frame.h"
#include "cJSON.h"
#include "caster_message.h"
#include "caster_state.h"
#include "certificate_check.h"
#include "certificate_request.h"
#include "check.h"
#include "firmware_file.h"
#include "code_message.h"
#include "code_page.h"
#include "code_state.h"
#include "mbedtls/x509_csr.h"
#include "gnss_message.h"
#include "gnss_seal.h"
#include "kept_text.h"
#include "log_filter.h"
#include "metric_table.h"
#include "motor_guard.h"
#include "mower_mode.h"
#include "name_answer.h"
#include "psa/crypto.h"
#include "server_state.h"
#include "shaft_motion.h"
#include "stream_table.h"
#include "test_command.h"
#include "test_sequence.h"
#include "wheel_control.h"

#define APART_S 0.00234 /* between the two readings of an encoder at 100 kHz */

static bool read_pair(shaft_motion_t *s, double turns, double speed, double apart, int64_t t)
{
    const double at[2] = {turns, turns + speed * apart};
    shaft_motion_reading_t pair[2];
    for (int i = 0; i < 2; i++) pair[i] = (shaft_motion_reading_t){(int64_t)floor(at[i] * 4096) & 4095, t + llround(i * apart * 1e6)};
    return shaft_motion_update(s, pair);
}

/* Turns a shaft at a speed that changes evenly, and reads it in rounds. Returns the turns at the last reading. */
static double turn(shaft_motion_t *s, double *turns, double from, double to, double seconds, double round, int64_t *t)
{
    double last = 0;
    for (double done = 0; done < seconds; done += round) {
        const double speed = from + (to - from) * done / seconds;
        read_pair(s, *turns, speed, APART_S, *t);
        last = *turns + speed * APART_S;
        *turns += (speed + (to - from) * round / seconds / 2) * round;
        *t += llround(round * 1e6);
    }
    return last;
}

static void shaft_tests(void)
{
    /* One pair is enough for the speed, whatever the shaft did before, and also across the step from 4095 to 0. */
    const double speeds[] = {0, 0.5, 5, 40, 108, 149, 150}, starts[] = {0, 0.3, 0.9999, 0.5};
    for (int sign = -1; sign <= 1; sign += 2) {
        for (int i = 0; i < 7; i++) {
            for (int k = 0; k < 4; k++) {
                shaft_motion_t s;
                shaft_motion_reset(&s);
                read_pair(&s, starts[k], sign * speeds[i], APART_S, 1000);
                CHECK_NEAR(s.speed, sign * speeds[i], 0.15);
                CHECK(s.turns == 0); /* the first pair is the start, not a movement */
                s.speed = -sign * 400;
                read_pair(&s, starts[k], sign * speeds[i], 0.00333, 21000);
                CHECK_NEAR(s.speed, sign * speeds[i], 0.15);
            }
        }
    }

    /* The counted turns, in the slowest, the usual and the fastest rounds */
    const double rounds[] = {0.05, 0.02, 0.01};
    for (int i = 0; i < 3; i++) {
        shaft_motion_t s;
        shaft_motion_reset(&s);
        double turns = 0;
        int64_t t = 1000;
        const double start = turn(&s, &turns, 0, 0, 0.1, rounds[i], &t);
        turn(&s, &turns, 0, 150, 0.3, rounds[i], &t);
        turn(&s, &turns, 150, 150, 1, rounds[i], &t);
        CHECK_NEAR(s.speed, 150, 0.15);
        turn(&s, &turns, 150, -150, 0.6, rounds[i], &t);
        CHECK_NEAR(turn(&s, &turns, -150, -150, 1, rounds[i], &t) - start, s.turns, 0.01);
        CHECK_NEAR(s.speed, -150, 0.15);

        for (double gap = 0; gap < 4 * rounds[i] - 1e-9; gap += rounds[i]) {
            turns -= 150 * rounds[i];
            t += llround(rounds[i] * 1e6);
        }
        CHECK_NEAR(turn(&s, &turns, -150, -150, rounds[i], rounds[i], &t) - start, s.turns, 0.01);

        const shaft_motion_t before = s;
        CHECK(!read_pair(&s, turns, -150, 0.00334, t));
        CHECK(!read_pair(&s, turns, -150, 0, t));
        CHECK(s.speed == before.speed && s.turns == before.turns && s.time_us == before.time_us);

        turn(&s, &turns, 0, 0, rounds[i], rounds[i], &t);
        CHECK(s.speed == 0);
    }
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
    battery_level_t b = {0};
    battery_level_update(&b, 12.6f, false, 0.1f);
    CHECK(b.average == 12.6f); /* the first reading */
    for (int i = 0; i < 100; i++) battery_level_update(&b, i % 2 ? 12.7f : 12.5f, false, 0.1f);
    CHECK_NEAR(b.average, 12.6f, 0.02f); /* noise is averaged */
    for (int i = 0; i < 10; i++) battery_level_update(&b, 11.6f, true, 0.1f);
    CHECK(b.average < 12.0f); /* a load shows within 1 s */
    b = (battery_level_t){0};
    for (int i = 0; i < 3; i++) battery_level_update(&b, 13.1f, false, 1);
    CHECK(b.level == 100); /* soon after the start */
    battery_level_update(&b, 12.2f, true, 1);
    for (int i = 0; i < 50; i++) battery_level_update(&b, 12.2f, false, 1);
    CHECK(b.level == 100); /* not at rest long enough after the motors */
    for (int i = 0; i < 200; i++) battery_level_update(&b, 12.2f, false, 1);
    CHECK_NEAR(b.level, 50, 0.5);
    for (int i = 0; i < 600; i++) battery_level_update(&b, 10.5f, true, 1);
    CHECK_NEAR(b.level, 50, 0.5); /* the drop under load does not count */
    for (int i = 0; i < 200; i++) battery_level_update(&b, 0.1f, false, 1);
    CHECK_NEAR(b.level, 50, 0.5); /* no battery connected */
    for (int i = 0; i < 100; i++) battery_level_update(&b, 13.0f, false, 1);
    CHECK_NEAR(b.level, 100, 0.5);
    for (int i = 0; i < 60; i++) battery_level_update(&b, 13.0f - i * 0.2f, false, 1); /* switched off: the voltage falls slowly */
    CHECK(b.level < 1);
    for (int i = 0; i < 3; i++) battery_level_update(&b, 13.0f, false, 1);
    CHECK(b.level == 100); /* connected again */
    b = (battery_level_t){0};
    for (int i = 0; i < 3; i++) battery_level_update(&b, 12.7f, false, 1);
    CHECK_NEAR(b.level, 87.5, 0.5); /* not full below the voltage of the charger */
}

static void mode_tests(void)
{
    enum { SERVER = 1, LINK = 2, IDLE = 1 << MOWER_MODE_IDLE, MANUAL = 1 << MOWER_MODE_MANUAL, FAULT = 1 << MOWER_MODE_FAULT };
    const int64_t s = 1000000;
    mower_mode_t m = {0};
    CHECK(mower_mode_allows(&m, LINK, IDLE, false) == MOWER_MODE_DONE);
    CHECK(mower_mode_allows(&m, LINK, MANUAL | FAULT, false) == MOWER_MODE_WRONG_MODE);
    CHECK(!mower_mode_steer(&m, LINK, 1, 1, 0, s));

    /* The side that started controls. The other one can only stop. */
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_MANUAL_START) == MOWER_MODE_DONE && m.control == LINK);
    CHECK(mower_mode_allows(&m, LINK, MANUAL, false) == MOWER_MODE_DONE && mower_mode_allows(&m, LINK, IDLE, false) == MOWER_MODE_WRONG_MODE);
    CHECK(mower_mode_allows(&m, SERVER, MANUAL, false) == MOWER_MODE_NOT_IN_CONTROL);
    CHECK(mower_mode_allows(&m, SERVER, IDLE, false) == MOWER_MODE_NOT_IN_CONTROL); /* before the wrong mode */
    CHECK(mower_mode_allows(&m, SERVER, IDLE | MANUAL, true) == MOWER_MODE_DONE);
    CHECK(mower_mode_allows(&m, SERVER, FAULT, true) == MOWER_MODE_WRONG_MODE);
    CHECK(!mower_mode_steer(&m, SERVER, 1, 1, 0, s) && !mower_mode_lose(&m, SERVER, true) && !mower_mode_lend(&m));

    /* Setpoints: in order, and the count starts again after a timeout. */
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_BLADE_ON) == MOWER_MODE_NO_SETPOINTS);
    CHECK(mower_mode_steer(&m, LINK, 7, 0.5f, 0, s) && !mower_mode_steer(&m, LINK, 7, 1, 0, s) && !mower_mode_steer(&m, LINK, 6, 1, 0, s));
    CHECK(m.forward == 0.5f);
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_BLADE_ON) == MOWER_MODE_DONE && m.blade);
    CHECK(!mower_mode_expire(&m, s + 399999));
    CHECK(mower_mode_expire(&m, s + 400000) && !mower_mode_expire(&m, s + 600000));
    CHECK(m.mode == MOWER_MODE_MANUAL && m.control == LINK && !m.blade && !m.moving);
    CHECK(mower_mode_steer(&m, LINK, 1, 0.2f, 0, 2 * s) && !m.blade);

    CHECK(mower_mode_obey(&m, SERVER, MOWER_MODE_STOP) == MOWER_MODE_DONE && m.mode == MOWER_MODE_IDLE && !m.control && !m.moving);
    mower_mode_obey(&m, SERVER, MOWER_MODE_MANUAL_START);
    CHECK(mower_mode_steer(&m, SERVER, 1, 1, 0, s) && mower_mode_obey(&m, SERVER, MOWER_MODE_BLADE_ON) == MOWER_MODE_DONE);
    CHECK(mower_mode_lose(&m, SERVER, true) && m.mode == MOWER_MODE_MANUAL && m.control == SERVER && !m.moving && !m.blade);
    CHECK(mower_mode_lose(&m, SERVER, false) && m.mode == MOWER_MODE_IDLE && !m.control);

    /* A fault stays until it is cleared. */
    mower_mode_obey(&m, LINK, MOWER_MODE_MANUAL_START);
    mower_mode_fail(&m);
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_STOP) == MOWER_MODE_DONE && m.mode == MOWER_MODE_FAULT);
    CHECK(mower_mode_allows(&m, LINK, IDLE, false) == MOWER_MODE_WRONG_MODE && mower_mode_allows(&m, LINK, FAULT, true) == MOWER_MODE_DONE);
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_CLEAR_FAULT) == MOWER_MODE_DONE && m.mode == MOWER_MODE_IDLE);

    /* A test over USB keeps the others away until it ended, also after a stop. */
    CHECK(mower_mode_lend(&m) && !mower_mode_lend(&m));
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_MANUAL_START) == MOWER_MODE_TEST_RUNS);
    mower_mode_obey(&m, LINK, MOWER_MODE_STOP);
    CHECK(m.test == MOWER_MODE_TEST_STOPPED);
    CHECK(mower_mode_obey(&m, LINK, MOWER_MODE_MANUAL_START) == MOWER_MODE_TEST_RUNS);
}

static void command_tests(void)
{
    test_command_t c = test_command_parse("  duty 100 -50.5 0 3 ");
    CHECK(c.kind == TEST_COMMAND_DUTY && c.value[0] == 100 && c.value[1] == -50.5f && c.value[3] == 3);
    c = test_command_parse("set wheel_ratio 0.27");
    CHECK(c.kind == TEST_COMMAND_SET && strcmp(c.name, "wheel_ratio") == 0 && c.value[0] == 0.27f);
    c = test_command_parse("run steps");
    CHECK(c.kind == TEST_COMMAND_RUN && strcmp(c.name, "steps") == 0);
    c = test_command_parse("wifi 012345678901234567890123456789012345678901234567890123456789012");
    CHECK(c.kind == TEST_COMMAND_WIFI && strlen(c.name) == 63);
    CHECK(test_command_parse("crash").kind == TEST_COMMAND_CRASH && test_command_parse("crash now").kind == TEST_COMMAND_INVALID);
    c = test_command_parse("outputs on");
    CHECK(c.kind == TEST_COMMAND_OUTPUTS && strcmp(c.name, "on") == 0);
    c = test_command_parse("silence 0.5");
    CHECK(c.kind == TEST_COMMAND_SILENCE && c.value[0] == 0.5f && test_command_parse("silence").kind == TEST_COMMAND_INVALID);
    CHECK(test_command_parse("bus").kind == TEST_COMMAND_BUS);
    CHECK(test_command_parse("position").kind == TEST_COMMAND_POSITION);
    const char *const bad[] = {"", "cert now", "run", "run steps now", "duty 1 2 3", "duty 1 2 3 x", "duty 1 2 3 nan", "duty 1 2 3 4 5",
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

static const char *check(const char *file, const char *wanted, certificate_check_t *out)
{
    char *text = read_certificate(file);
    const char *wrong = certificate_check_read(text, wanted, out);
    free(text);
    return wrong;
}

static void certificate_tests(void)
{
    certificate_check_t c;
    const char *const name = "mower-01.direct.rmx.lt";
    CHECK(!check("mower", NULL, &c) && strcmp(c.name, name) == 0);
    CHECK(c.until == 2087901296); /* 2036-02-29 12:34:56 */
    CHECK(!check("next", name, &c) && c.until == 2114380800);
    CHECK(!check("large", name, &c));
    CHECK(strstr(check("mixed", NULL, &c), "does not fit"));
    CHECK(strstr(check("other", name, &c), "another name") && !check("other", NULL, &c));
    CHECK(strstr(check("foreign", NULL, &c), "not for a name under"));
    CHECK(strstr(check("ca", NULL, &c), "private key")); /* a certificate without a key */
    CHECK(certificate_check_read("", NULL, &c));

    char *text = read_certificate("mower");
    char *last = strstr(text, "-----END CERTIFICATE-----");
    last = strstr(last + 1, "-----END CERTIFICATE-----");
    memcpy(last - 100, "??????????", 10); /* the intermediate is damaged */
    CHECK(strstr(certificate_check_read(text, NULL, &c), "not readable"));
    *strstr(text, "-----BEGIN CERTIFICATE-----") = 0;
    CHECK(certificate_check_read(text, NULL, &c)); /* only the key */
    free(text);
}

/* A question for name with the type, and an additional record as real clients send it. */
static size_t ask(uint8_t *m, const char *name, int type)
{
    static const uint8_t head[] = {0x12, 0x34, 1, 0, 0, 1, 0, 0, 0, 0, 0, 1};
    memcpy(m, head, sizeof head);
    size_t size = sizeof head;
    while (*name) {
        const size_t label = strcspn(name, ".");
        m[size++] = label;
        memcpy(m + size, name, label);
        size += label;
        name += label + (name[label] == '.');
    }
    const uint8_t tail[] = {0, 0, type, 0, 1, 0, 0, 41, 4, 0, 0, 0, 0, 0, 0, 0};
    memcpy(m + size, tail, sizeof tail);
    return size + sizeof tail;
}

static void name_tests(void)
{
    const char *const own = "mower-01.direct.rmx.lt";
    uint8_t m[512];
    const size_t question = 12 + 24 + 4;
    CHECK(ask(m, "Mower-01.DIRECT.rmx.lt", 1) == question + 11);
    CHECK(name_answer_write(m, question + 11, sizeof m, own) == question + 16);
    const uint8_t head[] = {0x12, 0x34, 0x85, 0, 0, 1, 0, 1, 0, 0, 0, 0}, address[] = {0, 4, 192, 168, 4, 1};
    CHECK(memcmp(m, head, sizeof head) == 0 && memcmp(m + question + 10, address, sizeof address) == 0);

    /* IPv6 or HTTPS record of the own name: it exists, but has none. Then a client uses the address above. */
    size_t size = ask(m, own, 28);
    CHECK(name_answer_write(m, size, sizeof m, own) == question && m[3] == 0 && m[7] == 0);

    const char *const others[] = {"app.rmx.lt", "mower-02.direct.rmx.lt", "direct.rmx.lt", "x.mower-01.direct.rmx.lt"};
    for (int i = 0; i < 4; i++) {
        size = ask(m, others[i], 1);
        CHECK(name_answer_write(m, size, sizeof m, own) == size - 11 && (m[3] & 15) == 5 && m[7] == 0);
    }
    size = ask(m, own, 1);
    CHECK(name_answer_write(m, size, sizeof m, "") == question && (m[3] & 15) == 5); /* no certificate, no own name */

    /* What is no question gets no answer: a short message, an answer, a label that is too long. */
    for (size_t i = 0; i < question; i++) {
        ask(m, own, 1);
        CHECK(name_answer_write(m, i, sizeof m, own) == 0);
    }
    size = ask(m, own, 1);
    m[2] = 0x80;
    CHECK(name_answer_write(m, size, sizeof m, own) == 0);
    size = ask(m, own, 1);
    m[12] = 0xC0;
    CHECK(name_answer_write(m, size, sizeof m, own) == 0);
    size = ask(m, own, 1);
    CHECK(name_answer_write(m, size, size, own) == 0); /* no room for the address */
}

/* The number of whole messages in the text. The last one is in out. */
static int read_messages(gnss_message_reader_t *reader, const char *text, size_t size, gnss_message_t *out)
{
    int count = 0;
    for (size_t i = 0; i < size; i++) count += gnss_message_read(reader, text[i], out);
    return count;
}

static int read_sealed(const char *text, gnss_message_t *out)
{
    gnss_message_reader_t reader = {0};
    char line[1000];
    return read_messages(&reader, line, gnss_seal(line, sizeof line, text), out);
}

#define BESTNAV(position, rest, speed) "BESTNAVA,97,GPS,FINE,2190,364622000,0,0,18,9;" position ",60.2,-8.4,WGS84,1.5,1.8,3.9,\"0\"," rest ",0.0,47,20,28,0,16,12,02,09," speed ",0.0015,0.02,0.01"
#define MOVES "SOL_COMPUTED,DOPPLER_VELOCITY,0.0,0.0,0.5,213.2"

static void gnss_tests(void)
{
    /* The example of the Unicore manual, with the checksum of the module */
    static const char recorded[] =
        "#BESTNAVA,97,GPS,FINE,2190,364622000,0,0,18,9;SOL_COMPUTED,SINGLE,40.07898353385,116.23662959156,60.2103,-8.4923,WGS84,1.6582,1.8339,"
        "3.9820,\"0\",0.000,0.000,47,28,28,0,16,12,02,09,SOL_COMPUTED,DOPPLER_VELOCITY,0.000,0.000,0.0014,213.210639,0.0015,00010002*673a8224\r\n";
    const size_t size = sizeof recorded - 1;
    gnss_message_reader_t reader = {0};
    gnss_message_t m;
    CHECK(read_messages(&reader, recorded, size, &m) == 1 && m.kind == GNSS_MESSAGE_SINGLE && m.satellites == 28);
    CHECK_NEAR(m.latitude, 40.07898353385, 1e-11);
    CHECK_NEAR(m.longitude, 116.23662959156, 1e-11);
    CHECK_NEAR(m.height, 60.2103, 1e-9);
    CHECK_NEAR(m.latitude_deviation, 1.6582, 1e-9);
    CHECK_NEAR(m.longitude_deviation, 1.8339, 1e-9);
    CHECK(m.moves_known && m.correction_age == 0);
    CHECK_NEAR(m.speed, 0.0014, 1e-9);
    CHECK_NEAR(m.track, 213.210639, 1e-9);
    CHECK(isinf(m.speed_deviation)); /* the example has no such field */

    /* A wrong bit at any place is found, and the next message is whole again. The line end has no checksum. */
    char line[1200];
    for (size_t i = 0; i < size - 2; i++) {
        for (int bit = 0; bit < 8; bit++) {
            memcpy(line, recorded, size);
            line[i] ^= 1 << bit;
            const bool letter_case = i >= size - 10 && line[i] == (recorded[i] ^ 0x20) && recorded[i] >= 'a'; /* a checksum in capital letters */
            CHECK(read_messages(&reader, line, size, &m) == letter_case);
            CHECK(read_messages(&reader, recorded, size, &m) == 1);
        }
    }
    /* A message that is cut at any place, with or without a line end, and one that lost a part in the middle */
    for (size_t cut = 0; cut < size - 2; cut++) {
        CHECK(read_messages(&reader, recorded, cut, &m) == 0 && read_messages(&reader, recorded, size, &m) == 1);
        CHECK(read_messages(&reader, recorded, cut, &m) == 0 && read_messages(&reader, "\r\n", 2, &m) == 0);
        if (cut == 0) continue;
        CHECK(read_messages(&reader, recorded, cut, &m) == 0 && read_messages(&reader, recorded + cut + 1, size - cut - 1, &m) == 0);
    }
    /* Too long, a zero byte, other messages of the module, and the end of a message alone */
    memset(line, 'x', sizeof line);
    line[0] = '#';
    CHECK(read_messages(&reader, line, sizeof line, &m) == 0 && read_messages(&reader, recorded, size, &m) == 1);
    memcpy(line, recorded, size);
    line[50] = 0;
    CHECK(read_messages(&reader, line, size, &m) == 0);
    static const char answer[] = "$command,BESTNAVA 0.1,response: OK*00\r\n$GNGGA,,,,,,0,,,,,,,,*78\r\n";
    CHECK(read_messages(&reader, answer, sizeof answer - 1, &m) == 0 && read_messages(&reader, "\r\n\r\n", 4, &m) == 0);
    CHECK(read_sealed("VERSIONA,97,GPS,FINE,2190,364622000,0,0,18,9;\"UM980\"", &m) == 0 && read_sealed("BESTNAVA,97", &m) == 0);

    /* Sentences: a GGA with a position, and the start of the module */
    static const struct { const char *text; gnss_message_sentence_t is; } places[] = {
        {"$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*47\r\n", GNSS_MESSAGE_GGA},
        {"$GNGGA,101010.00,5441.1234,N,02516.5678,E,4,12,0.6,120.3,M,28.1,M,1.0,0000*5B\r\n", GNSS_MESSAGE_GGA},
        {"$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,*48\r\n", GNSS_MESSAGE_NOTHING},
        {"$GPGGA,123519,4807.038,N,01131.000,E,1,08,0.9,545.4,M,46.9,M,,\r\n", GNSS_MESSAGE_NOTHING},
        {"$GPGGA,123519,4807.038,N,01131.000,E,1,08\r\n", GNSS_MESSAGE_NOTHING},
        {"$GNGGA,,,,,,0,,,,,,,,*78\r\n", GNSS_MESSAGE_NOTHING},
        {"$GPRMC,123519,A,4807.038,N,01131.000,E,022.4,084.4,230394,003.1,W*6A\r\n", GNSS_MESSAGE_NOTHING},
        {"$*00\r\n", GNSS_MESSAGE_NOTHING}, {"$\r\n", GNSS_MESSAGE_NOTHING},
        {"$devicename,COM2*64\r\n", GNSS_MESSAGE_START}, /* from the real module */
        {"$devicename,COM2*65\r\n", GNSS_MESSAGE_NOTHING},
        {"$devicename,COM2\r\n", GNSS_MESSAGE_NOTHING},
        {"$devicename,COM2*40\r\n", GNSS_MESSAGE_NOTHING},
        {"$command,UNLOG,response: OK*01\r\n", GNSS_MESSAGE_NOTHING},
    };
    for (size_t i = 0; i < sizeof places / sizeof *places; i++) {
        gnss_message_sentence_t found = GNSS_MESSAGE_NOTHING;
        for (const char *c = places[i].text; *c; c++) {
            const gnss_message_sentence_t now = gnss_message_read_sentence(&reader, *c);
            if (now == GNSS_MESSAGE_NOTHING) continue;
            CHECK(found == GNSS_MESSAGE_NOTHING && strlen(reader.line) == strlen(places[i].text) - 3 && strncmp(reader.line, places[i].text + 1, strlen(reader.line)) == 0);
            found = now;
        }
        CHECK(found == places[i].is);
    }

    static const struct { const char *text; gnss_message_kind_t kind; } kinds[] = {
        {BESTNAV("SOL_COMPUTED,SINGLE,1,2", "0.0", MOVES), GNSS_MESSAGE_SINGLE},
        {BESTNAV("SOL_COMPUTED,PSRDIFF,1,2", "1.5", MOVES), GNSS_MESSAGE_CODE_CORRECTED},
        {BESTNAV("SOL_COMPUTED,SBAS,1,2", "1.5", MOVES), GNSS_MESSAGE_CODE_CORRECTED},
        {BESTNAV("SOL_COMPUTED,NARROW_FLOAT,1,2", "1.5", MOVES), GNSS_MESSAGE_FLOAT},
        {BESTNAV("SOL_COMPUTED,L1_FLOAT,1,2", "1.5", MOVES), GNSS_MESSAGE_FLOAT},
        {BESTNAV("SOL_COMPUTED,NARROW_INT,1,2", "1.5", MOVES), GNSS_MESSAGE_FIXED},
        {BESTNAV("SOL_COMPUTED,NEW_KIND,1,2", "1.5", MOVES), GNSS_MESSAGE_NONE},
        {BESTNAV("INSUFFICIENT_OBS,NARROW_INT,1,2", "1.5", MOVES), GNSS_MESSAGE_NONE},
        {BESTNAV("INSUFFICIENT_OBS,NONE,0,0", "0.0", "INSUFFICIENT_OBS,NONE,0.0,0.0,0.0,0.0"), GNSS_MESSAGE_NONE},
    };
    for (size_t i = 0; i < sizeof kinds / sizeof *kinds; i++) CHECK(read_sealed(kinds[i].text, &m) == 1 && m.kind == kinds[i].kind && m.satellites == 20);
    CHECK(!m.moves_known);
    /* As the module on the board sent it, with an invented place */
    CHECK(read_sealed("BESTNAVA,97,GPS,FINE,2190,364622000,0,0,18,9;SOL_COMPUTED,SINGLE,12.34567890123,-45.67890123456,60.2103,-8.4923,WGS84,5.3374,8.8067,"
                      "9.1,\"0\",0.000,0.000,16,11,11,0,1,12,22,09,SOL_COMPUTED,DOPPLER_VELOCITY,0.000,0.000,0.0509,44.165417,0.0177,0.0511,0.0668", &m) == 1);
    CHECK_NEAR(m.speed_deviation, 0.0668, 1e-9);
    CHECK(m.satellites == 11 && m.moves_known);

    /* The checksum fits, but the content makes no sense. */
    static const char *const nonsense[] = {
        BESTNAV("SOL_COMPUTED,SINGLE,90.1,2", "0.0", MOVES), BESTNAV("SOL_COMPUTED,SINGLE,1,-180.1", "0.0", MOVES),
        BESTNAV("SOL_COMPUTED,SINGLE,nan,2", "0.0", MOVES),  BESTNAV("SOL_COMPUTED,SINGLE,,2", "0.0", MOVES),
        BESTNAV("SOL_COMPUTED,SINGLE,1x,2", "0.0", MOVES),   BESTNAV("SOL_COMPUTED,SINGLE,1,2", "-1", MOVES),
        BESTNAV("SOL_COMPUTED,SINGLE,1,2", "0.0", "SOL_COMPUTED,DOPPLER_VELOCITY,0.0,0.0,0.5,361"),
        BESTNAV("SOL_COMPUTED,SINGLE,1,2", "0.0", "SOL_COMPUTED,DOPPLER_VELOCITY,0.0,0.0,inf,1"),
        "BESTNAVA,97;SOL_COMPUTED,SINGLE,1,2,3", "BESTNAVA,97,no fields"};
    for (size_t i = 0; i < sizeof nonsense / sizeof *nonsense; i++) CHECK(read_sealed(nonsense[i], &m) == 0);
}

/* Gives the bytes to a new reader, and returns the last result that is not NONE. */
static bridge_frame_result_t read_frame(bridge_frame_reader_t *reader, const uint8_t *wire, size_t size, bridge_frame_t *out)
{
    bridge_frame_result_t last = BRIDGE_FRAME_NONE;
    for (size_t i = 0; i < size; i++) {
        const bridge_frame_result_t result = bridge_frame_read(reader, wire[i], out);
        if (result != BRIDGE_FRAME_NONE) last = result;
    }
    return last;
}

static void frame_tests(void)
{
    /* The examples of wiki Mower-Protocol, Control channel */
    const uint8_t question[] = {0x05, 0x02, 0x09, 0x44, 0xEA, 0x00};
    const uint8_t answer[] = {0x24, 0x02, 0x0A, 0x72, 0x6D, 0x78, 0x2D, 0x6D, 0x6F, 0x77, 0x65, 0x72, 0x2D, 0x67, 0x61, 0x74, 0x65, 0x77, 0x61, 0x79, 0x2C,
                              0x31, 0x2E, 0x30, 0x2E, 0x30, 0x2C, 0x31, 0x34, 0x64, 0x30, 0x32, 0x65, 0x65, 0x99, 0xF0, 0x00};
    static const char version[] = "rmx-mower-gateway,1.0.0,14d02ee";
    uint8_t wire[BRIDGE_FRAME_WIRE];
    bridge_frame_reader_t reader = {0};
    bridge_frame_t f;
    CHECK(bridge_frame_write(BRIDGE_FRAME_CONTROL, "\x09", 1, wire) == sizeof question && memcmp(wire, question, sizeof question) == 0);
    CHECK(read_frame(&reader, answer, sizeof answer, &f) == BRIDGE_FRAME_WHOLE && f.channel == BRIDGE_FRAME_CONTROL && f.size == sizeof version);
    CHECK(f.payload[0] == 0x0A && memcmp(f.payload + 1, version, f.size - 1) == 0 && bridge_frame_is_version(f.payload + 1, f.size - 1));

    /* Every size, with zeros, without zeros, and with every byte. One reader for all of them. */
    for (size_t size = 1; size <= BRIDGE_FRAME_PAYLOAD; size++) {
        for (int kind = 0; kind < 3; kind++) {
            uint8_t data[BRIDGE_FRAME_PAYLOAD];
            for (size_t i = 0; i < size; i++) data[i] = kind == 0 ? 0 : kind == 1 ? 0xFF : (uint8_t)(i * 7 + size);
            const size_t length = bridge_frame_write(BRIDGE_FRAME_MODEM, data, size, wire);
            CHECK(length == size + 5 && !memchr(wire, 0, length - 1) && wire[length - 1] == 0);
            CHECK(read_frame(&reader, wire, length, &f) == BRIDGE_FRAME_WHOLE && f.channel == BRIDGE_FRAME_MODEM);
            CHECK(f.size == size && memcmp(f.payload, data, size) == 0);
        }
    }
    CHECK(bridge_frame_write(BRIDGE_FRAME_MODEM, wire, 0, wire) == 0 && bridge_frame_write(BRIDGE_FRAME_MODEM, version, BRIDGE_FRAME_PAYLOAD + 1, wire) == 0);

    /* A wrong bit at any place is found, and the next frame is whole again. */
    for (size_t i = 0; i < sizeof answer - 1; i++) {
        for (int bit = 0; bit < 8; bit++) {
            memcpy(wire, answer, sizeof answer);
            wire[i] ^= 1 << bit;
            CHECK(read_frame(&reader, wire, sizeof answer, &f) == BRIDGE_FRAME_DAMAGED);
            CHECK(read_frame(&reader, answer, sizeof answer, &f) == BRIDGE_FRAME_WHOLE);
        }
    }
    /* A cut frame, a frame that is too long, empty frames, and a channel that nobody knows */
    CHECK(read_frame(&reader, answer, 10, &f) == BRIDGE_FRAME_NONE && read_frame(&reader, question, sizeof question, &f) == BRIDGE_FRAME_DAMAGED);
    for (int i = 0; i < 1000; i++) CHECK(bridge_frame_read(&reader, 0x11, &f) == BRIDGE_FRAME_NONE);
    CHECK(bridge_frame_read(&reader, 0, &f) == BRIDGE_FRAME_DAMAGED);
    CHECK(bridge_frame_read(&reader, 0, &f) == BRIDGE_FRAME_NONE && bridge_frame_read(&reader, 0, &f) == BRIDGE_FRAME_NONE);
    const size_t length = bridge_frame_write((bridge_frame_channel_t)3, "x", 1, wire);
    CHECK(read_frame(&reader, wire, length, &f) == BRIDGE_FRAME_DAMAGED);
    CHECK(read_frame(&reader, question, sizeof question, &f) == BRIDGE_FRAME_WHOLE);

    const char *const bad[] = {"", "a", "a,b", "a,b,", ",b,c", "a,,c", "a,b,c,d", "a,b,c\n", "a,b,\x80"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!bridge_frame_is_version((const uint8_t *)bad[i], strlen(bad[i])));
    char longest[98];
    memset(longest, 'x', sizeof longest);
    longest[1] = longest[3] = ',';
    CHECK(bridge_frame_is_version((const uint8_t *)longest, 96) && !bridge_frame_is_version((const uint8_t *)longest, 97));
}

static void file_tests(void)
{
    static uint8_t m[FIRMWARE_FILE_MESSAGE];
    char text[64], hash[32];
    size_t n;
    firmware_file_write_request(text, sizeof text, "c0", "1.2.3.bin", 7);
    CHECK(strcmp(text, "{\"request_id\":\"c0\",\"file\":\"1.2.3.bin\",\"chunk\":7}") == 0);

    /* The example of the header on wiki Mower-Protocol 12.2: a file of 4100 bytes, its second part */
    const uint8_t header[24] = {'R', 'M', 'F', 'W', 1, 1, 64, 0, 1, 0, 0, 0, 2, 0, 0, 0, 0x04, 0x10, 0, 0, 4, 0, 0, 0};
    memcpy(m, header, sizeof header);
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)"c0", 2, (uint8_t *)hash, sizeof hash, &n) == PSA_SUCCESS);
    memcpy(m + 24, hash, 8);
    firmware_file_part_t p;
    CHECK(firmware_file_read_part(m, 68, "c0", &p));
    CHECK(p.number == 1 && p.count == 2 && p.size == 4100 && p.length == 4 && p.data == m + 64 && p.hash == m + 32);
    CHECK(!firmware_file_read_part(m, 68, "c1", &p) && !firmware_file_read_part(m, 67, "c0", &p) && !firmware_file_read_part(m, 63, "c0", &p));
    for (int i = 0; i < 8; i++) {
        m[i] ^= 1;
        CHECK(!firmware_file_read_part(m, 68, "c0", &p));
        m[i] ^= 1;
    }
    CHECK(firmware_file_read_error("{\"request_id\":\"c0\",\"error\":{\"code\":\"not_found\"}}", "c0"));
    const char *const other[] = {"", "{}", "[]", "{\"request_id\":\"c0\"}", "{\"request_id\":\"c1\",\"error\":{}}", "{\"request_id\":1,\"error\":{}}",
                                 "{\"request_id\":\"c0\",\"error\":{\"code\":\"internal\"}}"};
    for (size_t i = 0; i < sizeof other / sizeof *other; i++) CHECK(!firmware_file_read_error(other[i], "c0"));

    /* Parts out of order, too many, of another file or with a wrong length */
    static uint8_t data[4100];
    uint8_t whole[32];
    CHECK(psa_hash_compute(PSA_ALG_SHA_256, data, sizeof data, whole, sizeof whole, &n) == PSA_SUCCESS);
    const firmware_file_part_t a = {0, 2, 4100, whole, data, 4096}, b = {1, 2, 4100, whole, data + 4096, 4};
    firmware_file_t f = {0};
    CHECK(firmware_file_add(&f, &a) && !firmware_file_is_whole(&f) && !firmware_file_add(&f, &a));
    firmware_file_part_t wrong = b;
    wrong.length = 3;
    CHECK(!firmware_file_add(&f, &wrong));
    wrong = b;
    wrong.size = 4099;
    CHECK(!firmware_file_add(&f, &wrong));
    CHECK(firmware_file_add(&f, &b) && firmware_file_is_whole(&f) && !firmware_file_add(&f, &b) && firmware_file_finish(&f));
    const firmware_file_part_t bad[] = {{0, 1, 0, whole, data, 0}, {0, 3, 4100, whole, data, 4096}, {0, 0, 4100, whole, data, 4096}, {1, 2, 4100, whole, data, 4}};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        f = (firmware_file_t){0};
        CHECK(!firmware_file_add(&f, &bad[i]) && !firmware_file_finish(&f));
    }
    data[5] = 1;
    f = (firmware_file_t){0};
    CHECK(firmware_file_add(&f, &a) && firmware_file_add(&f, &b) && !firmware_file_finish(&f));
}

static void request_tests(void)
{
    char *key = certificate_request_make_key(), *other = certificate_request_make_key();
    CHECK(key && other && strcmp(key, other) != 0 && strstr(key, "PRIVATE KEY"));
    char *request = certificate_request_write(key);
    CHECK(request && strlen(request) <= 2048 && !strstr(request, "PRIVATE"));
    /* The same key again, and it proves that the mower has it */
    mbedtls_x509_csr read;
    mbedtls_pk_context pair;
    mbedtls_x509_csr_init(&read);
    mbedtls_pk_init(&pair);
    CHECK(mbedtls_x509_csr_parse(&read, (unsigned char *)request, strlen(request) + 1) == 0);
    CHECK(mbedtls_pk_parse_key(&pair, (unsigned char *)key, strlen(key) + 1, NULL, 0) == 0 && mbedtls_pk_check_pair(&read.pk, &pair) == 0);
    mbedtls_x509_csr_free(&read);
    mbedtls_pk_free(&pair);
    CHECK(!certificate_request_write("not a key"));
    /* A certificate without a name of a mower is no login certificate. */
    certificate_check_t c;
    char *link = read_certificate("mower");
    CHECK(strstr(certificate_check_read_login(link, link, NULL, &c), "another name"));
    CHECK(strstr(certificate_check_read_login(link, key, NULL, &c), "does not fit"));
    CHECK(certificate_check_read_login("", key, NULL, &c));
    free(link);
    free(request);
    free(key);
    free(other);
}

#define SECRET "kP3vX0c9T1mQ7yLr5uZbN8wEoH2sJdGfA6iVtRnC-_4"
#define CODE(device, user, link, rest) "{\"device_code\":\"" device "\",\"user_code\":\"" user "\",\"link\":\"" link "\"," rest "}"
#define TIMES "\"expires_in\":900,\"interval\":5"
#define LINK "https://app.rmx.lt/approve#WDJB-MJHT"

static void message_tests(void)
{
    const char *const server = "https://app.rmx.lt";
    code_message_code_t c;
    CHECK(code_message_read_code(CODE(SECRET, "WDJB-MJHT", LINK, TIMES), server, &c));
    CHECK(strcmp(c.device_code, SECRET) == 0 && strcmp(c.user_code, "WDJB-MJHT") == 0 && strcmp(c.link, LINK) == 0 && c.expires_in_s == 900 && c.interval_s == 5);
    /* What goes on the page cannot hold HTML, and the link stays on the server. */
    const char *const bad[] = {
        "", "[]", "{", "{}", CODE("short", "WDJB-MJHT", LINK, TIMES), CODE(SECRET "x", "WDJB-MJHT", LINK, TIMES),
        CODE(SECRET, "WDJBMJHTX", LINK, TIMES), CODE(SECRET, "wdjb-mjht", LINK, TIMES), CODE(SECRET, "WDJB-MJH<", LINK, TIMES),
        CODE(SECRET, "WDJB-MJHT", "https://app.rmx.lt.example.com/a", TIMES), CODE(SECRET, "WDJB-MJHT", "https://app.rmx.lt/\\\"><script>", TIMES),
        CODE(SECRET, "WDJB-MJHT", "http://app.rmx.lt/a", TIMES), CODE(SECRET, "WDJB-MJHT", LINK, "\"expires_in\":900"),
        CODE(SECRET, "WDJB-MJHT", LINK, "\"expires_in\":-1,\"interval\":5"), CODE(SECRET, "WDJB-MJHT", LINK, "\"expires_in\":1e99,\"interval\":5"),
        CODE(SECRET, "WDJB-MJHT", LINK, "\"expires_in\":\"900\",\"interval\":5")};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(!code_message_read_code(bad[i], server, &c));

    char *text = code_message_write_ask("a\nb");
    CHECK(strcmp(text, "{\"csr\":\"a\\nb\"}") == 0);
    free(text);
    text = code_message_write_collect("x");
    CHECK(strcmp(text, "{\"device_code\":\"x\"}") == 0);
    free(text);

    code_message_certificates_t got;
    CHECK(code_message_read_certificates("{\"name\":\"a\",\"login_cert\":\"b\\n\",\"link_cert\":\"c\"}", &got));
    CHECK(strcmp(got.name, "a") == 0 && strcmp(got.login, "b\n") == 0 && strcmp(got.link, "c") == 0);
    code_message_free(&got);
    code_message_free(&got);
    const char *const half[] = {"", "{}", "{\"name\":\"a\",\"login_cert\":\"b\"}", "{\"name\":\"\",\"login_cert\":\"b\",\"link_cert\":\"c\"}", "{\"name\":1,\"login_cert\":\"b\",\"link_cert\":\"c\"}"};
    for (size_t i = 0; i < sizeof half / sizeof *half; i++) {
        CHECK(!code_message_read_certificates(half[i], &got));
        code_message_free(&got);
    }
}

#define S 1000000LL

static void code_state_tests(void)
{
    code_state_t s;
    code_state_begin(&s);
    CHECK(code_state_next(&s, true, true, 1 * S) == CODE_STATE_REST); /* nobody has the page open */
    code_state_open(&s, 1 * S);
    CHECK(code_state_next(&s, false, true, 2 * S) == CODE_STATE_REST && code_state_next(&s, true, false, 2 * S) == CODE_STATE_REST);
    CHECK(code_state_next(&s, true, true, 2 * S) == CODE_STATE_ASK && code_state_next(&s, true, true, 17 * S) == CODE_STATE_REST);

    /* The waiting time grows from 5 to 60 s, and an answer makes it short again. */
    code_state_open(&s, 20 * S);
    int64_t now = 20 * S;
    const int waits[] = {5, 10, 20, 40, 60, 60};
    for (int i = 0; i < 6; i++) {
        code_state_take_answer(&s, CODE_STATE_ASK, i % 2 ? 503 : 0, 0, now);
        code_state_open(&s, now + waits[i] * S - 1);
        CHECK(s.trouble && code_state_next(&s, true, true, now + waits[i] * S - 1) == CODE_STATE_REST);
        now += waits[i] * S;
        CHECK(code_state_next(&s, true, true, now) == CODE_STATE_ASK);
    }
    code_state_take_code(&s, 900, 5, now);
    CHECK(!s.trouble && code_state_minutes(&s, now) == 15 && code_state_minutes(&s, now + 841 * S) == 1 && code_state_minutes(&s, now + 900 * S) == 0);
    CHECK(code_state_next(&s, true, true, now + 4 * S) == CODE_STATE_REST);
    now += 1000 * S; /* the time is over: the mower still asks, because the approval can come in the last second */
    CHECK(code_state_next(&s, true, true, now) == CODE_STATE_COLLECT);
    code_state_take_answer(&s, CODE_STATE_COLLECT, 0, 0, now);
    CHECK(code_state_next(&s, true, true, now + 5 * S - 1) == CODE_STATE_REST && code_state_next(&s, true, true, now + 5 * S) == CODE_STATE_COLLECT);
    code_state_take_answer(&s, CODE_STATE_COLLECT, 429, 30, now);
    CHECK(code_state_next(&s, true, true, now + 30 * S - 1) == CODE_STATE_REST && code_state_next(&s, true, true, now + 30 * S) == CODE_STATE_COLLECT);
    code_state_take_answer(&s, CODE_STATE_COLLECT, 404, 0, now);
    CHECK(s.phase == CODE_STATE_IDLE && code_state_next(&s, true, true, now) == CODE_STATE_REST);
    code_state_open(&s, now);
    CHECK(code_state_next(&s, true, true, now) == CODE_STATE_ASK);
    /* 404 while it asks for a code is a wrong server, not an old code. */
    code_state_take_answer(&s, CODE_STATE_ASK, 404, 0, now);
    CHECK(s.trouble && code_state_next(&s, true, true, now) == CODE_STATE_REST);

    /* The first load after a failure shows it, also after the page was open all the time. The second one starts again. */
    code_state_take_answer(&s, CODE_STATE_ASK, 400, 0, now);
    CHECK(s.phase == CODE_STATE_FAILED && code_state_next(&s, true, true, now + 100 * S) == CODE_STATE_REST);
    code_state_open(&s, now);
    CHECK(s.phase == CODE_STATE_FAILED && code_state_next(&s, true, true, now) == CODE_STATE_REST);
    code_state_open(&s, now);
    CHECK(s.phase == CODE_STATE_IDLE && code_state_next(&s, true, true, now) == CODE_STATE_ASK);
}

static void page_tests(void)
{
    /* The longest texts fit. */
    char link[CODE_MESSAGE_LINK_SIZE] = {0};
    memset(link, 'x', sizeof link - 1);
    char *text = code_page_write(&(code_page_t){.kind = CODE_PAGE_WAITING, .refused = true, .code = "WDJB-MJHT", .link = link, .minutes = 1});
    CHECK(strstr(text, "WDJB-MJHT") && strstr(text, "1 more minute.") && strstr(text, "no internet now") && strstr(text, "</html>"));
    CHECK(strstr(text, "refused") < strstr(text, "WDJB-MJHT") && strstr(text, "refresh"));
    free(text);
}

/* The s to the next login */
static int wait_after(server_state_t *s, bool refused, int64_t now_s)
{
    server_state_end(s, refused, now_s * 1000000);
    int wait = 0;
    while (!server_state_is_due(s, (now_s + wait) * 1000000)) wait++;
    CHECK(!server_state_is_up(s));
    server_state_open(s);
    return wait;
}

static void server_state_tests(void)
{
    server_state_t s = {0};
    CHECK(server_state_is_due(&s, 0) && !server_state_is_up(&s));
    server_state_end(&s, false, 0); /* nothing is open */
    CHECK(server_state_is_due(&s, 0) && !s.tried);
    server_state_open(&s);

    /* Both the login and the server make the link. Each start counts, also at the same time. */
    server_state_hear(&s, true, 0);
    CHECK(s.links == 0);
    server_state_connect(&s, 5);
    CHECK(!server_state_is_up(&s));
    server_state_hear(&s, true, 5);
    server_state_hear(&s, true, 6); /* the same message again is no start */
    CHECK(server_state_is_up(&s) && s.links == 1 && s.changed_us == 5);
    CHECK(!server_state_is_ready(&s));
    server_state_subscribe(&s);
    CHECK(server_state_is_ready(&s));
    server_state_hear(&s, false, 7);
    CHECK(!server_state_is_ready(&s));
    server_state_hear(&s, true, 7);
    CHECK(server_state_is_up(&s) && s.links == 2);

    /* 10 s, and failed logins in between do not start them again */
    server_state_end(&s, false, 1000000);
    server_state_open(&s);
    server_state_subscribe(&s); /* a late answer of the connection before */
    CHECK(!s.subscribed);
    server_state_end(&s, false, 9000000);
    CHECK(!server_state_is_lost(&s, 10999999) && server_state_is_lost(&s, 11000000));

    static const int waits[] = {2, 4, 8, 16, 32, 60, 60}, refused[] = {60, 120, 240, 300, 300};
    s = (server_state_t){.open = true};
    for (int i = 0; i < 7; i++) CHECK(wait_after(&s, false, 100 * i) == waits[i]);
    for (int i = 0; i < 5; i++) CHECK(wait_after(&s, true, 1000 + i) == refused[i]);
    CHECK(s.refused);
    CHECK(wait_after(&s, false, 2000) == 60 && !s.refused);
    server_state_connect(&s, 3000000000);
    CHECK(wait_after(&s, false, 3119) == 60); /* a short connection */
    server_state_connect(&s, 4000000000);
    CHECK(wait_after(&s, false, 4120) == 2);
    server_state_hurry(&s);
    CHECK(server_state_is_due(&s, 0));
}

static int caster_wait_after(caster_state_t *s, bool refused, int64_t now_s)
{
    caster_state_end(s, refused, now_s * 1000000);
    CHECK(!caster_state_is_due(s, s->next_us - 1) && caster_state_is_due(s, s->next_us));
    return s->next_us / 1000000 - now_s;
}

static void caster_state_tests(void)
{
    static const int waits[] = {10, 20, 40, 80, 160, 300, 300}, refused[] = {600, 1200, 2400, 3600, 3600};
    caster_state_t s = {0};
    CHECK(caster_state_is_due(&s, 0));
    for (int i = 0; i < 7; i++) CHECK(caster_wait_after(&s, false, 1000 * i) == waits[i]);
    for (int i = 0; i < 5; i++) CHECK(caster_wait_after(&s, true, 10000 + i) == refused[i]);
    CHECK(caster_wait_after(&s, false, 20000) == 300);
    caster_state_hear(&s, 30000 * 1000000LL);
    caster_state_hear(&s, 30100 * 1000000LL);
    CHECK(caster_wait_after(&s, false, 30119) == 300); /* a short connection */
    caster_state_hear(&s, 40000 * 1000000LL);
    CHECK(caster_wait_after(&s, false, 40120) == 10 && caster_wait_after(&s, false, 40200) == 20);
}

static caster_message_answer_t answer(const char *text, size_t *end) { return caster_message_read_answer(text, strlen(text), end); }

static void caster_message_tests(void)
{
    char out[640];
    static const char wanted[] = "GET /MNT1 HTTP/1.0\r\nHost: caster.example:2101\r\nUser-Agent: NTRIP rmx-mower/1.0\r\nAuthorization: Basic dXNlcjpwYXNz\r\n\r\n$GNGGA\r\n";
    CHECK(caster_message_write_request(out, sizeof out, "caster.example", 2101, "MNT1", "user", "pass", "$GNGGA\r\n") == sizeof wanted - 1 && strcmp(out, wanted) == 0);
    CHECK(caster_message_write_request(out, sizeof wanted, "caster.example", 2101, "MNT1", "user", "pass", "$GNGGA\r\n") == sizeof wanted - 1);
    CHECK(caster_message_write_request(out, sizeof wanted - 1, "caster.example", 2101, "MNT1", "user", "pass", "$GNGGA\r\n") == 0);
    static const struct { const char *user, *password, *text; } logins[] = {
        {"ab", "c", "Basic YWI6Yw==\r\n"}, {"u", "p1", "Basic dTpwMQ==\r\n"}, {"u", "", "Basic dTo=\r\n"}, {"user", "\xC4\x8D:", "Basic dXNlcjrEjTo=\r\n"}};
    for (size_t i = 0; i < sizeof logins / sizeof *logins; i++) {
        CHECK(caster_message_write_request(out, sizeof out, "h", 1, "m", logins[i].user, logins[i].password, "") && strstr(out, logins[i].text));
    }
    CHECK(caster_message_write_request(out, sizeof out, "h", 1, "m", "", "p", "") && !strstr(out, "Authorization"));
    char longest[65] = {0}, gga[128] = {0};
    memset(longest, 'x', 64);
    memset(gga, 'y', 127);
    CHECK(caster_message_write_request(out, sizeof out, longest, 65535, longest, longest, longest, gga));

    size_t end = 0;
    static const char *const streams[] = {"ICY 200 OK\r\nXY", "HTTP/1.1 200 OK\r\nContent-Type: gnss/data\r\n\r\nXY"};
    for (int i = 0; i < 2; i++) {
        const size_t size = strlen(streams[i]) - 2;
        for (size_t cut = 0; cut < size; cut++) CHECK(caster_message_read_answer(streams[i], cut, &end) == CASTER_MESSAGE_PART);
        CHECK(answer(streams[i], &end) == CASTER_MESSAGE_STREAM && end == size);
    }
    static const struct { const char *text; caster_message_answer_t is; } answers[] = {
        {"HTTP/1.0 401 Unauthorized\r\n", CASTER_MESSAGE_LOGIN}, {"HTTP/1.1 403 Forbidden\r\n", CASTER_MESSAGE_LOGIN}, {"ICY 401 Unauthorized\r\n", CASTER_MESSAGE_LOGIN},
        {"ERROR - Bad Password\r\n", CASTER_MESSAGE_LOGIN}, {"HTTP/1.1 404 Not Found\r\n", CASTER_MESSAGE_MOUNTPOINT}, {"SOURCETABLE 200 OK\r\n", CASTER_MESSAGE_MOUNTPOINT},
        {"HTTP/1.1 200 OK\r\nContent-Type: gnss/sourcetable\r\n\r\nSTR;", CASTER_MESSAGE_MOUNTPOINT}, {"HTTP/1.1 500 Oops\r\n", CASTER_MESSAGE_OTHER},
        {"HTTP/1.1\r\n", CASTER_MESSAGE_OTHER}, {"some text\r\n", CASTER_MESSAGE_OTHER}, {"\r\n", CASTER_MESSAGE_OTHER}};
    for (size_t i = 0; i < sizeof answers / sizeof *answers; i++) CHECK(answer(answers[i].text, &end) == answers[i].is);
    static char big[1100];
    memset(big, 'a', sizeof big);
    CHECK(caster_message_read_answer(big, sizeof big, &end) == CASTER_MESSAGE_OTHER);
    memcpy(big, "HTTP/1.1 200 OK\r\n", 17);
    CHECK(caster_message_read_answer(big, 1024, &end) == CASTER_MESSAGE_PART && caster_message_read_answer(big, sizeof big, &end) == CASTER_MESSAGE_OTHER);

    /* The example of the RTCM standard, message 1005 */
    static const uint8_t example[] = {0xD3, 0x00, 0x13, 0x3E, 0xD7, 0xD3, 0x02, 0x02, 0x98, 0x0E, 0xDE, 0xEF, 0x34,
                                      0xB4, 0xBD, 0x62, 0xAC, 0x09, 0x41, 0x98, 0x6F, 0x33, 0x36, 0x0B, 0x98};
    uint8_t data[50 * sizeof example];
    size_t skip;
    for (size_t cut = 0; cut < sizeof example; cut++) CHECK(caster_message_find_correction(example, cut, &skip) == 0 && skip == 0);
    CHECK(caster_message_find_correction(example, sizeof example, &skip) == sizeof example && skip == 0);
    for (size_t i = 0; i < 8 * sizeof example; i++) { /* a damaged one, also with a wrong length, hides none of the good ones after it */
        for (int k = 0; k < 50; k++) memcpy(data + k * sizeof example, example, sizeof example);
        data[i / 8] ^= 1 << i % 8;
        CHECK(caster_message_find_correction(data, sizeof data, &skip) == sizeof example && skip == sizeof example);
    }
    memcpy(data, "\r\n\xD3\xD3", 4);
    memcpy(data + 4, example, sizeof example);
    CHECK(caster_message_find_correction(data, 4 + sizeof example, &skip) == sizeof example && skip == 4);
    CHECK(caster_message_find_correction((const uint8_t *)"UNLOG\r\n", 7, &skip) == 0 && skip == 7);
}

/* The server reads the catalogue again only with a new revision. After a change of the table, raise REVISION in metric_table.c, and put the new
 * numbers here. */
#define CATALOGUE_REVISION 4
#define CATALOGUE_CHECKSUM 3739474028u

static void metric_tests(void)
{
    static const char *const required[] = {"name", "label", "description", "unit", "kind", "type", "period", "rates", "chart"};
    uint32_t checksum = 2166136261u;
    int metrics = 0, parts = 0;
    for (; metric_table_part(parts); parts++) {
        char *text = metric_table_write_part(parts);
        CHECK(text && strlen(text) <= 4096);
        for (const char *c = text; *c; c++) checksum = (checksum ^ (uint8_t)*c) * 16777619u;
        cJSON *part = cJSON_Parse(text);
        CHECK(cJSON_GetObjectItem(part, "revision")->valueint == CATALOGUE_REVISION);
        const cJSON *list = cJSON_GetObjectItem(part, "metrics"), *m;
        CHECK(parts == 0 ? !list : cJSON_GetArraySize(list) > 0 && cJSON_IsString(cJSON_GetObjectItem(part, "label")));
        cJSON_ArrayForEach(m, list) {
            for (size_t i = 0; i < sizeof required / sizeof *required; i++) CHECK(cJSON_GetObjectItem(m, required[i]));
            metrics++;
        }
        cJSON_Delete(part);
        free(text);
    }
    CHECK(metrics == METRIC_TABLE_METRICS + 2 && !metric_table_part(parts + 1)); /* and the two families of the topics */
    if (checksum != CATALOGUE_CHECKSUM) fprintf(stderr, "the catalogue has the checksum %uu\n", checksum);
    CHECK(checksum == CATALOGUE_CHECKSUM);
    char *index = metric_table_write_part(0);
    cJSON *root = cJSON_Parse(index);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItem(root, "parts")) == parts - 1);
    cJSON_Delete(root);
    free(index);

    double value[METRIC_TABLE_METRICS];
    for (int i = 0; i < METRIC_TABLE_METRICS; i++) value[i] = NAN;
    value[METRIC_TABLE_LONGITUDE] = -25.123456789;
    value[METRIC_TABLE_FIX] = 4;
    value[METRIC_TABLE_BLADE_ON] = 1;
    char *text = metric_table_write_telemetry(7, 1794650000.25, 1u << METRIC_TABLE_LATITUDE | 1u << METRIC_TABLE_LONGITUDE | 1u << METRIC_TABLE_FIX | 1u << METRIC_TABLE_BLADE_ON,
                                              value, &(metric_table_topic_t){"cmd/ack", "up", 4000000000u}, 1);
    CHECK(strcmp(text, "{\"time\":1794650000.250,\"boot\":7,\"metrics\":{\"position.lat\":null,\"position.lon\":-25.12345679,\"gnss.fix\":4,\"blade.on\":true,"
                       "\"usage.mqtt.up.cmd/ack\":4000000000}}") == 0);
    free(text);
    text = metric_table_write_telemetry(7, 0, 0, value, NULL, 0);
    CHECK(strcmp(text, "{\"time\":null,\"boot\":7,\"metrics\":{}}") == 0);
    free(text);

    /* The longest message: each metric, and 24 topics in both directions */
    metric_table_topic_t topics[48];
    for (int i = 0; i < 48; i++) topics[i] = (metric_table_topic_t){"mower/status/server", "down", 4000000000u};
    for (int i = 0; i < METRIC_TABLE_METRICS; i++) value[i] = 4294967295.0;
    text = metric_table_write_telemetry(4294967295u, 1794650000.25, UINT32_MAX >> (32 - METRIC_TABLE_METRICS), value, topics, 48);
    CHECK(text && strlen(text) <= 4096);
    free(text);
}

static void kept_tests(void)
{
    static uint32_t memory[64 / sizeof(uint32_t) + 6];
    char text[32];
    memset(memory, 0x5A, sizeof memory); /* after a loss of power, anything */
    kept_text_t *k = kept_text_init(memory, sizeof memory);
    CHECK(k->first == 0 && k->next == 0 && kept_text_read(k, 0, text, sizeof text) == 0);

    /* Many times around, with each size: the newest ones are whole, and the numbers go on after a restart. */
    for (unsigned i = 0; i < 500; i++) {
        memset(text, 'a' + i % 26, sizeof text);
        kept_text_add(k, text, i % 23 + 1);
        k = kept_text_init(memory, sizeof memory);
        CHECK(k->next == i + 1 && k->next - k->first >= (i ? 2 : 1));
        for (uint32_t n = k->first; n != k->next; n++) {
            memset(text, 0, sizeof text);
            CHECK(kept_text_read(k, n, text, sizeof text) == n % 23 + 1);
            CHECK(strlen(text) == n % 23 + 1 && strspn(text, (char[]){'a' + n % 26, 0}) == strlen(text));
        }
    }
    const uint32_t first = k->first;
    kept_text_remove(k, first - 1); /* gone already */
    CHECK(k->first == first);
    kept_text_remove(k, first);
    CHECK(k->first == first + 1 && kept_text_read(k, first, text, sizeof text) == 0 && kept_text_read(k, first + 1, NULL, 0) > 0);
    kept_text_remove(k, k->next - 1);
    CHECK(k->first == k->next && k->used == 0);
    kept_text_add(k, memory, 100); /* longer than the ring */
    CHECK(k->first == k->next);
    kept_text_add(k, "one", 3);
    for (size_t i = 0; i < sizeof *k / sizeof *memory; i++) { /* a damaged head, each word of it */
        uint32_t copy[sizeof memory / sizeof *memory];
        memcpy(copy, memory, sizeof copy);
        CHECK(kept_text_init(copy, sizeof copy)->used == 5);
        copy[i] ^= 0x100;
        CHECK(kept_text_init(copy, sizeof copy)->used == 0);
    }
}

static void filter_tests(void)
{
    static const struct { const char *text, *clean; } line[] = {
        {"password=hunter2 is wrong", "password=*** is wrong"},
        {"{\"Password\": \"two words\", \"n\":1}", "{\"Password\": ***, \"n\":1}"},
        {"{\\\"token\\\":\\\"abc\\\"}", "{\\\"token\\\":***}"},
        {"Authorization: Basic dXNlcjpwYXNz", "Authorization: ***"},
        {"ntrip://some:one@caster.example:2101/BASE", "ntrip://***@caster.example:2101/BASE"},
        {"https://app.rmx.lt/a@b", "https://app.rmx.lt/a@b"},
        {"got -----BEGIN PRIVATE KEY-----\\nMIGHAgEAMBMG", "got ***"},
        {"MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQg==", "***"},
        {"key 9f86d081884c7d659a2feaa0c55ad015a3bf4f1b", "key ***"},
        {"code BCDF-GHJK.", "code ***."}, {"(WXZT-RRRR)", "(***)"}, {"TEST-CODE ABCD-EFGH", "TEST-CODE ABCD-EFGH"},
        {"IMEI 490154203237518", "IMEI ***"}, {"+CCID: 89014103211118510720", "+CCID: ***"}, {"uptime 1234567890123", "uptime 1234567890123"},
        {"30 7d fe 01 02 03 04", "***"}, {"0x30, 0x7d, 0xfe, 0x01, 0x02, 0x03", "***"}, {"at 12:30:45 10 20", "at 12:30:45 10 20"},
        {"got ip:10.64.12.7, mask", "got ip:***, mask"}, {"version 1.2.3", "version 1.2.3"},
        {"the module does not answer", "the module does not answer"}, {"no password is stored. Type wifi <password>", "no password is stored. Type wifi <password>"},
        {"components/features/direct_link/impl", "components/features/direct_link/impl"}, {"", ""},
        {"my cat likes fish, my cat", "*** likes fish, ***"}, {"abc", "abc"},
    };
    static const char *const secrets[] = {NULL, "my cat", "abc", ""};
    for (size_t i = 0; i < sizeof line / sizeof *line; i++) {
        char text[200];
        strcpy(text, line[i].text);
        log_filter_clean(text, secrets, 4);
        if (strcmp(text, line[i].clean) != 0) fprintf(stderr, "%s: %s\n", line[i].text, text);
        CHECK(strcmp(text, line[i].clean) == 0);
    }
}

static bool count_topic(unsigned n, const char **topic, uint32_t *up, uint32_t *down)
{
    *topic = n ? "telemetry" : "cmd";
    *up = 4000000000u + n;
    *down = 10 + n;
    return n < 2;
}

static const char *start(stream_table_t *t, int side, const char *session, const char *metrics, int rate, float hold)
{
    const char *text = NULL;
    const char *error = stream_table_start(t, side, &(stream_table_request_t){session, metrics, rate, hold}, count_topic, &text);
    CHECK(!error == !text);
    return error ? error : "done";
}

/* Runs so many ticks. Counts the messages, and keeps the last one. */
static int run_streams(stream_table_t *t, int ticks, char **last)
{
    int messages = 0, side;
    double value[METRIC_TABLE_METRICS];
    for (int i = 0; i < METRIC_TABLE_METRICS; i++) value[i] = i;
    value[METRIC_TABLE_ACCURACY] = NAN;
    for (int i = 0; i < ticks; i++) {
        stream_table_next(t);
        stream_table_add(t, value, count_topic, 1794650000 + t->tick * 0.01);
        for (char *text; (text = stream_table_take(t, &side)); messages++) {
            CHECK(strlen(text) <= 4096);
            free(*last);
            *last = text;
        }
    }
    return messages;
}

static void stream_tests(void)
{
    stream_table_t t = {0};
    char *last = NULL;
    /* 100 samples per second, five messages. A sample has the values in the order of the metrics. */
    CHECK(strcmp(start(&t, 1, "a", "[\"battery.v\",\"drive.left.rpm\"]", 100, 1), "done") == 0 && stream_table_used(&t) == 200);
    CHECK(run_streams(&t, 100, &last) == 5);
    CHECK(strncmp(last, "{\"session\":\"a\",\"index\":80,\"time\":1794650000.810,\"rate\":100,\"metrics\":[\"battery.v\",\"drive.left.rpm\"],\"samples\":[[9.00,13.0],[9.00,", 128) == 0);
    cJSON *json = cJSON_Parse(last);
    CHECK(json && cJSON_GetArraySize(cJSON_GetObjectItem(json, "samples")) == 20);
    cJSON_Delete(json);

    /* The end of the hold, also in the middle of a message. Then the same session starts from 0. */
    CHECK(strcmp(start(&t, 1, "a", "[\"battery.v\",\"drive.left.rpm\"]", 100, 0.5f), "done") == 0);
    CHECK(run_streams(&t, 200, &last) == 3 && strstr(last, "\"index\":140,") && !t.first && stream_table_used(&t) == 0);
    CHECK(strcmp(start(&t, 1, "a", "[\"gnss.accuracy\",\"usage.mqtt.up.telemetry\",\"usage.mqtt.down.cmd\"]", 10, 60), "done") == 0);
    CHECK(run_streams(&t, 20, &last) == 1 && strstr(last, "\"index\":0,") && strstr(last, "\"samples\":[[null,4000000001,10],[null,4000000001,10]]}"));

    /* A request that is wrong changes nothing. */
    static const struct { const char *metrics; int rate; } bad[] = {
        {"[]", 10}, {"[7]", 10}, {"{}", 10}, {"[\"battery.a\"]", 10}, {"[\"battery.v\"]", 30}, {"[\"battery.v\"]", 1000}, {"[\"battery.pct\"]", 1}, {"[\"position.lat\"]", 20},
        {"[\"usage.mqtt.up.*\"]", 1}, {"[\"usage.mqtt.up.event\"]", 1}, {"[\"usage.mqtt.up.cmd\"]", 20}, {"[\"battery.v\",\"position.lat\"]", 100}, {"[\"\"]", 1}};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) CHECK(strcmp(start(&t, 1, "b", bad[i].metrics, bad[i].rate, 10), "bad_request") == 0);
    CHECK(strcmp(start(&t, 1, "a", "[\"battery.v\"]", 10, 10), "bad_request") == 0 && stream_table_used(&t) == 30);

    /* 400 values per second, and no more. Each side has its own sessions. */
    CHECK(strcmp(start(&t, 1, "c", "[\"battery.v\",\"blade.rpm\",\"drive.left.rpm\"]", 100, 60), "done") == 0);
    CHECK(strcmp(start(&t, 2, "c", "[\"battery.v\"]", 100, 60), "over_budget") == 0 && stream_table_used(&t) == 330);
    CHECK(strcmp(start(&t, 2, "c", "[\"battery.v\"]", 50, 60), "done") == 0 && strcmp(start(&t, 2, "d", "[\"battery.v\",\"blade.rpm\"]", 10, 60), "done") == 0);
    CHECK(stream_table_used(&t) == 400 && strcmp(start(&t, 2, "e", "[\"usage.total.up\"]", 1, 60), "over_budget") == 0);
    CHECK(run_streams(&t, 100, &last) == 20);
    stream_table_stop(&t, 2, "a");
    CHECK(stream_table_used(&t) == 400);
    stream_table_stop(&t, 2, NULL);
    CHECK(stream_table_used(&t) == 330);
    stream_table_stop(&t, 1, "c");
    CHECK(stream_table_used(&t) == 30);
    stream_table_stop(&t, 1, NULL);
    CHECK(!t.first);

    /* Without a clock */
    start(&t, 1, "a", "[\"battery.v\"]", 10, 60);
    for (int i = 0; i < 20; i++) {
        stream_table_next(&t);
        stream_table_add(&t, (double[METRIC_TABLE_METRICS]){0}, NULL, 0);
    }
    int side;
    char *early = stream_table_take(&t, &side);
    CHECK(side == 1 && strstr(early, "\"index\":0,\"time\":null,"));
    free(early);
    stream_table_stop(&t, 1, NULL);

    /* 16 streams, and the longest message */
    for (int i = 0; i < 17; i++) CHECK(strcmp(start(&t, 1, (char[]){'a' + i, 0}, "[\"usage.total.up\"]", 1, 60), i < 16 ? "done" : "over_budget") == 0);
    stream_table_stop(&t, 1, NULL);
    char metrics[4096] = "[";
    while (strlen(metrics) < 2180) strcat(metrics, "\"usage.total.up\",");
    metrics[strlen(metrics) - 1] = ']';
    CHECK(strcmp(start(&t, 1, "a", metrics, 1, 60), "done") == 0 && run_streams(&t, 100, &last) == 1);
    json = cJSON_Parse(last);
    CHECK(json);
    cJSON_Delete(json);
    strcpy(metrics + strlen(metrics) - 1, ",\"usage.total.up\",\"usage.total.up\"]");
    CHECK(strcmp(start(&t, 1, "b", metrics, 1, 60), "bad_request") == 0);
    stream_table_stop(&t, 1, NULL);
    free(last);
}

static void axle_tests(void)
{
    static const axle_position_size_t size = {.track_width = 0.375f, .ahead = 0.18f};
    axle_position_t a = {.heading = NAN};
    double latitude = 60, longitude = 20;
    axle_position_move(&a, &size, &latitude, &longitude);
    CHECK(latitude == 60 && longitude == 20);

    /* A turn on the spot gives no first heading, and a drive gives it after 0.4 s. */
    for (int i = 0; i < 10; i++) {
        axle_position_roll(&a, &size, -0.2f, 0.2f, 0.1f);
        axle_position_look(&a, &size, 10);
    }
    CHECK(isnan(a.heading));
    for (int i = 0; i < 4; i++) {
        CHECK(isnan(a.heading));
        axle_position_roll(&a, &size, 0.2f, 0.2f, 0.1f);
        axle_position_look(&a, &size, 90);
    }
    CHECK_NEAR(a.heading, 90, 0.01);

    /* The antenna is 0.18 m east of the axle. At 60 degrees north, a degree of longitude is half as long. */
    axle_position_move(&a, &size, &latitude, &longitude);
    CHECK_NEAR(latitude, 60, 1e-9);
    CHECK_NEAR((20 - longitude) * 111195 / 2, 0.18, 1e-4);

    /* The wheels turn it to the left by a quarter turn. While it stands, nothing changes, whatever the antenna says. */
    const float quarter = 3.14159265f / 2 * 0.375f / 2;
    axle_position_roll(&a, &size, -quarter, quarter, 1);
    CHECK_NEAR(remainderf(a.heading, 360), 0, 0.01);
    for (int i = 0; i < 50; i++) {
        axle_position_roll(&a, &size, 0, 0, 0.1f);
        axle_position_look(&a, &size, 200);
    }
    CHECK_NEAR(remainderf(a.heading, 360), 0, 0.01);

    /* Backward the antenna moves south, and the front still points north. The first look belongs to the way before. */
    axle_position_look(&a, &size, NAN);
    for (int i = 0; i < 50; i++) {
        axle_position_roll(&a, &size, -0.2f, -0.2f, 0.1f);
        axle_position_look(&a, &size, 180);
    }
    CHECK_NEAR(remainderf(a.heading, 360), 0, 0.01);

    /* Somebody turned the lifted mower by 60 degrees: a drive of some seconds finds it. */
    for (int i = 0; i < 60; i++) {
        axle_position_roll(&a, &size, 0.2f, 0.2f, 0.1f);
        axle_position_look(&a, &size, 300);
    }
    CHECK_NEAR(a.heading, 300, 0.5);
}

int main(void)
{
    CHECK(psa_crypto_init() == PSA_SUCCESS);
    shaft_tests();
    mix_tests();
    control_tests();
    guard_tests();
    battery_tests();
    command_tests();
    mode_tests();
    sequence_tests();
    certificate_tests();
    request_tests();
    message_tests();
    code_state_tests();
    server_state_tests();
    caster_state_tests();
    caster_message_tests();
    metric_tests();
    axle_tests();
    kept_tests();
    filter_tests();
    stream_tests();
    page_tests();
    name_tests();
    gnss_tests();
    frame_tests();
    file_tests();
    puts("logic: all passed");
}
