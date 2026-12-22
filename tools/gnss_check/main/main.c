/* Connects the USB console to the GNSS module: typed lines go to the module, and everything that it sends is printed. */
#include "driver/uart.h"
#include "esp_err.h"

#define CONSOLE UART_NUM_0
#define GNSS UART_NUM_1
#define GNSS_TX 5
#define GNSS_RX 4
#define BUFFER 4096

static void copy(uart_port_t from, uart_port_t to)
{
    char data[256];
    const int size = uart_read_bytes(from, data, sizeof data, pdMS_TO_TICKS(10));
    if (size > 0) uart_write_bytes(to, data, size);
}

void app_main(void)
{
    const uart_config_t line = {
        .baud_rate = 115200,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(CONSOLE, BUFFER, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_driver_install(GNSS, BUFFER, 0, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(GNSS, &line));
    ESP_ERROR_CHECK(uart_set_pin(GNSS, GNSS_TX, GNSS_RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    /* The empty line ends a byte that the start of the UART can send. Without it, the module refuses the command. */
    static const char ask[] = "\r\nLOG GNGGA ONCE\r\n";
    uart_write_bytes(GNSS, ask, sizeof ask - 1);
    while (true) {
        copy(CONSOLE, GNSS);
        copy(GNSS, CONSOLE);
    }
}
