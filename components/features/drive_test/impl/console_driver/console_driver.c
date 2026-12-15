#include <stdint.h>
#include "console_driver.h"
#include "driver/uart.h"

#define PORT UART_NUM_0

static size_t s_length;
static bool s_too_long;

esp_err_t console_driver_open(void)
{
    return uart_is_driver_installed(PORT) ? ESP_OK : uart_driver_install(PORT, 1024, 0, 0, NULL, 0);
}

bool console_driver_read(char *line, size_t size)
{
    static char text[96];
    uint8_t c;
    while (uart_read_bytes(PORT, &c, 1, 0) == 1) {
        if (c != '\r' && c != '\n') {
            if (s_length < sizeof text - 1 && s_length < size - 1) text[s_length++] = c;
            else s_too_long = true;
            continue;
        }
        const bool whole = s_length > 0 && !s_too_long;
        for (size_t i = 0; i < s_length; i++) line[i] = text[i];
        line[s_length] = 0;
        s_length = 0;
        s_too_long = false;
        if (whole) return true;
    }
    return false;
}
