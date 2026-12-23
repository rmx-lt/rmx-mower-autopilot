#include "button_driver.h"
#include "driver/gpio.h"

#define BUTTON 35 /* BOOT, low = pressed */

esp_err_t button_driver_open(void)
{
    const gpio_config_t pin = {.pin_bit_mask = 1ULL << BUTTON, .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    return gpio_config(&pin);
}

bool button_driver_read(void) { return gpio_get_level(BUTTON) == 0; }
