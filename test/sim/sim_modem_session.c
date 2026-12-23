/* Takes the place of modem_session.cpp, which needs esp_modem: one session with the simulated modem. */
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gateway_link_data.h"
#include "modem_session.h"
#include "sim_gateway.h"

bool sim_internet = true;
bool sim_internet_dead;
int sim_sessions, sim_dials;
static bool s_connected;

esp_err_t modem_session_init(unsigned priority, uint32_t stack_size) { return ESP_OK; }

bool modem_session_open(void)
{
    sim_sessions++;
    gateway_link_data_start();
    return true;
}

bool modem_session_answers(void)
{
    char text[64] = {0};
    gateway_link_data_write("AT\r", 3, 0);
    vTaskDelay(20);
    gateway_link_data_read(text, sizeof text - 1, 0);
    return strstr(text, "OK");
}

bool modem_session_has_network(void) { return sim_radio_on && modem_session_answers(); }

bool modem_session_connect(uint32_t timeout_ms)
{
    sim_dials++;
    sim_internet_dead = false;
    vTaskDelay(300);
    return s_connected = sim_internet;
}

bool modem_session_is_connected(void) { return s_connected && sim_internet && sim_radio_on && sim_modem_on && sim_gateway_connected; }

bool modem_session_reaches(const char *host, uint16_t port, uint32_t timeout_ms) { return modem_session_is_connected() && !sim_internet_dead; }

bool modem_session_close(void)
{
    s_connected = false;
    const bool answers = modem_session_answers();
    gateway_link_data_stop();
    return answers;
}
