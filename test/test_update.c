/* The update of the firmware against a server that this file plays. Each step is one start of the mower, in its own
 * process. The flash goes from one to the next in a file. */
#ifndef _WIN32
#include <sys/wait.h>
#endif
#include "check.h"
#include "control.h"
#include "control_receive.h"
#include "direct_link.h"
#include "esp_system.h"
#include "motion.h"
#include "sim.h"
#include "sim_firmware.h"
#include "sim_gateway.h"
#include "storage_firmware.h"
#include "storage_password_edit.h"
#include "storage_update.h"
#include "update.h"
#include "update_link.h"
#include "update_start.h"

#define SIZE (9 * 4096)

static uint8_t s_image[0x20000];
static size_t s_size;
static char s_heard[1 << 18]; /* what the server got from control */
static char s_request[256];   /* the open one, or empty */
static int s_requests, s_last;
static bool s_silent, s_refuse;
static int s_break = -1; /* the part that comes damaged */

static bool heard(const char *text) { return strstr(s_heard, text) != NULL; }

#define HEARD(text) do { if (!heard(text)) { fprintf(stderr, "%s%s", s_heard, sim_output()); CHECK(heard(text)); } } while (0)

static void listen(const char *type, const char *json)
{
    if (strcmp(type, "telemetry") == 0) return;
    const size_t at = strlen(s_heard);
    snprintf(s_heard + at, sizeof s_heard - at, "%s %s\n", type, json);
}

static bool request(const char *json)
{
    s_requests++;
    snprintf(s_request, sizeof s_request, "%s", json);
    return true;
}

static void take_image(const char *name) { s_size = read_firmware(name, s_image, sizeof s_image); }

/* Answers the open request, as wiki Mower-Protocol 12 says. */
static void serve(void)
{
    char id[64], file[140];
    unsigned part;
    if (!s_request[0] || s_silent) return;
    CHECK(sscanf(s_request, "{\"request_id\":\"%63[^\"]\",\"file\":\"%139[^\"]\",\"chunk\":%u}", id, file, &part) == 3);
    s_request[0] = 0;
    s_last = part;
    if (s_refuse) {
        char text[200];
        update_link_receive_error("{\"request_id\":\"other\",\"error\":{\"code\":\"not_found\",\"message\":\"x\"}}");
        snprintf(text, sizeof text, "{\"request_id\":\"%s\",\"error\":{\"code\":\"not_found\",\"message\":\"no such file\"}}", id);
        update_link_receive_error(text);
        return;
    }
    uint8_t m[SIM_PART_MAX];
    update_link_receive_chunk(m, write_part(m, s_image, s_size, "other", part)); /* the answer to another request */
    const size_t size = write_part(m, s_image, s_size, id, part);
    if ((int)part == s_break) m[100] ^= 1;
    update_link_receive_chunk(m, size);
}

static void run(double seconds)
{
    for (int i = 0; i < seconds * 50; i++) {
        serve();
        sim_run(0.02);
    }
}

static int s_command;
static void command(control_side_t side, const char *cmd)
{
    char text[400];
    s_heard[0] = 0;
    snprintf(text, sizeof text, "{\"id\":\"c%d\",\"cmd\":\"%s}", ++s_command, cmd);
    control_receive_message(side, "cmd", text);
}

static void steer(double v, double seconds)
{
    static int seq;
    for (int i = 0; i < seconds * 10; i++) {
        char text[64];
        snprintf(text, sizeof text, "{\"seq\":%d,\"v\":%g,\"w\":0}", ++seq, v);
        control_receive_message(CONTROL_LINK, "drive", text);
        run(0.1);
    }
}

static void order(const char *more)
{
    char text[200];
    snprintf(text, sizeof text, "ota\",\"version\":\"1.1.0\"%s", more);
    command(CONTROL_SERVER, text);
    HEARD("\"state\":\"accepted\"");
}

/* The version stays, and the mower is free again. */
static void ends_with(const char *error, double seconds)
{
    char text[64];
    run(seconds);
    snprintf(text, sizeof text, "\"state\":\"failed\",\"error\":\"%s\"", error);
    HEARD(text);
    CHECK(strcmp(sim_firmware_next(), "1.0.0") == 0);
    command(CONTROL_SERVER, "manual_start\"");
    HEARD("\"state\":\"done\"");
    command(CONTROL_SERVER, "manual_stop\"");
    s_silent = s_refuse = false;
    s_break = -1;
}

static void open_server(void)
{
    control_open(CONTROL_SERVER, listen, NULL);
    update_link_open(request);
}

static void first_step(void)
{
    take_image("1.0.0");
    CHECK(s_size == SIZE);
    sim_firmware_start_with(s_image, SIZE);
}

static void refuse(void)
{
    first_step();
    sim_battery_volts = 11; /* never a reason to refuse */
    sim_boot();
    CHECK(update_start_init("", 1, 1) == ESP_OK && update_init() == ESP_OK && update_link_init() == ESP_OK && storage_update_init() == ESP_OK && storage_firmware_init() == ESP_OK);
    run(2);
    open_server();
    HEARD("\"previous\":null");
    take_image("1.1.0");

    control_open(CONTROL_LINK, listen, NULL);
    command(CONTROL_LINK, "ota\",\"version\":\"1.1.0\"");
    HEARD("unknown_cmd");
    command(CONTROL_LINK, "ota\"");
    HEARD("unknown_cmd");
    const char *const bad[] = {"", ",\"version\":\"\"", ",\"version\":\"1 1\"", ",\"version\":\"12345678901234567890123456789012\"", ",\"version\":\"1.1.0\",\"file\":\"a/b\"",
                               ",\"version\":\"1.1.0\",\"size\":\"1\"", ",\"version\":\"1.1.0\",\"size\":-1"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char text[200];
        snprintf(text, sizeof text, "ota\"%s", bad[i]);
        command(CONTROL_SERVER, text);
        HEARD("bad_request");
    }
    command(CONTROL_SERVER, "ota\",\"version\":\"1.0.0\"");
    HEARD("same_version");

    sim_signal = -110;
    run(80);
    command(CONTROL_SERVER, "ota\",\"version\":\"1.1.0\"");
    HEARD("low_signal");
    sim_signal = -71;
    run(65);

    /* The phone drives with the blade. After its end the shafts still turn, and nothing is asked before they stand. */
    command(CONTROL_LINK, "manual_start\"");
    steer(0.5, 1);
    command(CONTROL_LINK, "blade\",\"on\":true,\"rpm\":2000");
    HEARD("\"done\"");
    steer(0.5, 3);
    command(CONTROL_SERVER, "ota\",\"version\":\"1.1.0\"");
    HEARD("not_in_control");
    command(CONTROL_LINK, "manual_stop\"");
    CHECK(sim_shaft[2].speed > 10);
    order("");
    const int id = s_command;
    for (int i = 0; i < 500 && !s_requests; i++) sim_run(0.01);
    CHECK(s_requests == 1 && sim_shaft[2].speed < 1);
    CHECK(strstr(s_request, "\"file\":\"1.1.0.bin\",\"chunk\":0"));

    /* Nobody can start a motor now. */
    command(CONTROL_LINK, "manual_start\"");
    HEARD("\"busy\"");
    command(CONTROL_SERVER, "ota\",\"version\":\"1.2.0\"");
    HEARD("\"busy\"");
    command(CONTROL_LINK, "network\"");
    HEARD("\"done\"");
    sim_clear();
    sim_type("run steps");
    sim_run(1);
    CHECK(strstr(sim_output(), "an update runs"));
    command(CONTROL_LINK, "stop\"");
    HEARD("\"done\"");
    ends_with("cancelled", 1);

    /* The same id again gets the final answer again. */
    const int last = s_command;
    s_command = id - 1;
    command(CONTROL_SERVER, "ota\",\"version\":\"1.1.0\"");
    HEARD("\"cancelled\"");
    s_command = last;

    s_refuse = true;
    order(",\"file\":\"other.bin\"");
    ends_with("download_failed", 1);
    order(",\"size\":4096");
    ends_with("bad_size", 1);
    s_break = 5;
    order("");
    ends_with("bad_image", 3);
    take_image("1.1.1");
    order("");
    ends_with("bad_image", 1);
    CHECK(s_last == 0); /* seen in the first part */
    take_image("gateway");
    order("");
    ends_with("bad_image", 1);
    take_image("other_key");
    order("");
    ends_with("bad_image", 3);
    CHECK(s_last == 8);
    take_image("unsigned");
    order("");
    ends_with("bad_image", 3);
    take_image("1.1.0");

    /* The server is silent, or the connection stays away. */
    s_silent = true;
    s_requests = 0;
    order("");
    run(55);
    CHECK(!heard("download_failed"));
    ends_with("download_failed", 7);
    CHECK(s_requests == 6);
    s_request[0] = 0;
    update_link_close();
    order("");
    run(290);
    CHECK(!heard("download_failed"));
    ends_with("download_failed", 15);
    CHECK(sim_saves_while_moving == 0 && sim_mutex_errors == 0);
}

/* Only the parts without their buffer are missing. */
static void no_buffers(void)
{
    first_step();
    sim_no_buffers = true;
    sim_boot();
    run(1);
    CHECK(strstr(sim_output(), "no memory for updates"));
    CHECK(storage_password_edit_set("fake-password-1") == ESP_OK && direct_link_init(1, 1) == ESP_ERR_NO_MEM);
    CHECK(strstr(sim_output(), "the link does not start: no memory"));
    open_server();
    take_image("1.1.0");
    order("");
    run(1);
    HEARD("The mower has no memory for updates");
    ends_with("failed", 0);
    control_open(CONTROL_LINK, listen, NULL);
    command(CONTROL_LINK, "manual_start\"");
    HEARD("\"done\"");
    steer(0.5, 1);
    CHECK(sim_shaft[0].speed != 0);
    CHECK(sim_mutex_errors == 0);
}

static void install(void)
{
    first_step();
    sim_boot();
    run(1);
    open_server();
    take_image("1.1.0");
    order(",\"size\":36864");
    while (s_last < 4) run(0.02);
    /* A loss of 4 minutes, with an answer that never comes */
    s_silent = true;
    run(1);
    update_link_close();
    s_request[0] = 0;
    s_silent = false;
    run(240);
    CHECK(!heard("failed"));
    s_requests = 0;
    update_link_open(request);
    run(0.2);
    CHECK(s_last >= 4 && s_requests < 9); /* it goes on, and does not start again */
    run(60);
    CHECK(!"the mower restarts");
}

static void confirm(void)
{
    sim_boot();
    CHECK(strcmp(sim_firmware_next(), "1.1.0") == 0);
    run(100);
    /* The state is there, and the server is not reached yet. */
    control_open(CONTROL_SERVER, listen, NULL);
    command(CONTROL_SERVER, "ota\",\"version\":\"1.1.0\"");
    HEARD("\"state\":\"accepted\"");
    command(CONTROL_LINK, "manual_start\"");
    control_open(CONTROL_LINK, listen, NULL);
    command(CONTROL_LINK, "manual_start\"");
    HEARD("\"busy\"");
    s_heard[0] = 0;
    update_link_open(request);
    run(1);
    HEARD("\"firmware\":\"1.1.0\",\"previous\":\"1.0.0\",\"partition\":\"ota_1\"");
    HEARD("cmd/ack {\"id\":\"c1\",\"cmd\":\"ota\",\"ok\":true,\"state\":\"done\",\"result\":{\"version\":\"1.1.0\",\"previous\":\"1.0.0\",\"partition\":\"ota_1\"}");
    CHECK(strstr(s_heard, "state {") < strstr(s_heard, "cmd/ack"));
    command(CONTROL_LINK, "manual_start\"");
    HEARD("\"done\"");
    command(CONTROL_LINK, "stop\"");
    run(1);
    esp_restart();
}

static void next(void)
{
    sim_boot();
    run(1);
    open_server();
    run(1);
    HEARD("\"firmware\":\"1.1.0\",\"previous\":\"1.0.0\"");
    CHECK(!heard("cmd/ack"));
    take_image("1.2.0");
    command(CONTROL_SERVER, "ota\",\"version\":\"1.2.0\"");
    run(60);
    CHECK(!"the mower restarts");
}

static void trial(void)
{
    sim_boot();
    CHECK(strcmp(sim_firmware_next(), "1.2.0") == 0);
    run(298);
    printf("on trial for 298 s\n");
    fflush(stdout);
    run(4);
    CHECK(!"the mower restarts");
}

static void crash(void)
{
    sim_boot();
    CHECK(strcmp(sim_firmware_next(), "1.2.0") == 0);
    esp_restart();
}

/* The old version again, while the phone already drives */
static void back(void)
{
    sim_boot();
    CHECK(strcmp(sim_firmware_next(), "1.1.0") == 0);
    control_open(CONTROL_LINK, listen, NULL);
    command(CONTROL_LINK, "manual_start\"");
    HEARD("\"done\"");
    steer(0.5, 1);
    s_heard[0] = 0;
    open_server();
    steer(0.5, 1);
    HEARD("\"cmd\":\"ota\",\"ok\":false,\"state\":\"failed\",\"error\":\"rolled_back\"");
    HEARD("\"firmware\":\"1.1.0\",\"previous\":\"1.0.0\",\"partition\":\"ota_1\"");
    storage_update_t stored;
    storage_update_get(&stored);
    CHECK(stored.id[0] && sim_saves_while_moving == 0);
    command(CONTROL_LINK, "stop\"");
    run(1);
    storage_update_get(&stored);
    CHECK(!stored.id[0]);
    esp_restart();
}

/* The power goes away in the middle of the download. */
static void power_loss(void)
{
    sim_boot();
    run(1);
    open_server();
    take_image("1.2.0");
    command(CONTROL_SERVER, "ota\",\"version\":\"1.2.0\"");
    while (s_last < 4) run(0.02);
    esp_restart();
}

static void after_loss(void)
{
    sim_boot();
    CHECK(strcmp(sim_firmware_next(), "1.1.0") == 0);
    run(1);
    open_server();
    run(1);
    HEARD("\"error\":\"download_failed\"");
    CHECK(sim_mutex_errors == 0);
}

static const struct { const char *name; void (*run)(void); int result; bool fresh; } s_step[] = {
    {"no_buffers", no_buffers, 0, true}, {"refuse", refuse, 0, true}, {"install", install, SIM_RESTART, true}, {"confirm", confirm, SIM_RESTART},
    {"next", next, SIM_RESTART}, {"trial", trial, SIM_RESTART}, {"back", back, SIM_RESTART},
    {"next", next, SIM_RESTART}, {"crash", crash, SIM_RESTART}, {"back", back, SIM_RESTART},
    {"power_loss", power_loss, SIM_RESTART}, {"after_loss", after_loss, 0},
};

int main(int count, char **arguments)
{
    sim_restart_file = "update_flash.bin";
    for (size_t i = 0; i < sizeof s_step / sizeof *s_step; i++) {
        if (count > 1) {
            if (strcmp(arguments[1], s_step[i].name) != 0) continue;
            if (!s_step[i].fresh) sim_firmware_start();
            s_step[i].run();
            fflush(stdout);
            _Exit(0);
        }
        char line[1024];
        snprintf(line, sizeof line, "\"%s\" %s", arguments[0], s_step[i].name);
        int result = system(line);
#ifndef _WIN32
        result = WEXITSTATUS(result);
#endif
        printf("%s: %d\n", s_step[i].name, result);
        CHECK(result == s_step[i].result);
    }
    puts("update: all passed");
}
