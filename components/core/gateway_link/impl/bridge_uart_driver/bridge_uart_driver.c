#include "bridge_uart_driver.h"
#include "driver/uart.h"

#define PORT UART_NUM_1
#define TX 32
#define RX 33
#define RX_BUFFER 4096 /* 44 ms of the link at full speed, 350 ms of the modem */

esp_err_t bridge_uart_driver_open(void)
{
    if (uart_is_driver_installed(PORT)) return ESP_OK;
    const uart_config_t line = {
        .baud_rate = 921600,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t err = uart_driver_install(PORT, RX_BUFFER, 0, 0, NULL, 0);
    if (err == ESP_OK) err = uart_param_config(PORT, &line);
    /* The pins come last: a FIFO that overflows before the driver reads it gives each later byte too late */
    if (err == ESP_OK) err = uart_set_pin(PORT, TX, RX, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    return err;
}

size_t bridge_uart_driver_read(uint8_t *out, size_t size, uint32_t timeout_ms)
{
    if (uart_read_bytes(PORT, out, 1, pdMS_TO_TICKS(timeout_ms)) != 1) return 0;
    const int more = uart_read_bytes(PORT, out + 1, size - 1, 0);
    return 1 + (more > 0 ? more : 0);
}

void bridge_uart_driver_write(const uint8_t *data, size_t size) { uart_write_bytes(PORT, data, size); }
