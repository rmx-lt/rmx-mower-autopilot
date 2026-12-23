#include <math.h>
#include <stdbool.h>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_private/panic_internal.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "hal/gpio_ll.h"
#include "motor_bus.h"
#include "motor_bus_out.h"
#include "motor_output_driver.h"
#include "motor_output_driver_close.h"

#define OUTPUT_ENABLE 3 /* high = off */
#define HUB_CHANNEL 1
#define ADDRESS 0x40
#define OFF_AFTER_US 100000
#define CHANNELS 6

#define MODE1 0x00
#define MODE1_RUN 0x20 /* auto-increment, awake, ALLCALL off: it has the address of the hub */
#define MODE1_SLEEP 0x10
#define MODE1_RESTART 0x80 /* can be set after a restart of the processor alone */
#define MODE2 0x01
#define MODE2_PUSH_PULL 0x04
#define CHANNEL0 0x06
#define ALL_OFF_H 0xFD
#define PRESCALE 0xFE
#define PRESCALE_1017_HZ 0x05 /* 25 MHz / 4096 / (5 + 1) */
#define FULL 0x10

static const uint8_t s_forward[MOTOR_OUTPUT_COUNT] = {1, 0, 4};
static const uint8_t s_backward[MOTOR_OUTPUT_COUNT] = {3, 2, 5};
static esp_timer_handle_t s_limit;

static void off(void *arg) { gpio_set_level(OUTPUT_ENABLE, 1); }

static esp_err_t set(uint8_t reg, uint8_t value)
{
    return motor_bus_out_write(HUB_CHANNEL, ADDRESS, (uint8_t[]){reg, value}, 2);
}

/* A second open sets the board up again: it can lose its power while the processor keeps running. */
esp_err_t motor_output_driver_open(void)
{
    off(NULL); /* the level before the direction, so that the pin never goes low */
    const gpio_config_t pin = {.pin_bit_mask = 1ULL << OUTPUT_ENABLE, .mode = GPIO_MODE_OUTPUT};
    esp_err_t err = gpio_config(&pin);
    if (err == ESP_OK && !s_limit) {
        err = esp_timer_create(&(esp_timer_create_args_t){.callback = off, .name = "motor_limit"}, &s_limit);
    }
    if (err == ESP_OK) err = motor_bus_open();
    if (err == ESP_OK) err = set(ALL_OFF_H, FULL);
    if (err == ESP_OK) err = set(MODE1, MODE1_RUN | MODE1_SLEEP); /* PRESCALE needs the sleep bit */
    if (err == ESP_OK) err = set(PRESCALE, PRESCALE_1017_HZ);
    if (err == ESP_OK) err = set(MODE1, MODE1_RUN);
    if (err == ESP_OK) err = set(MODE2, MODE2_PUSH_PULL);
    if (err != ESP_OK) return err;
    esp_rom_delay_us(500); /* the oscillator starts */
    uint8_t mode;
    err = motor_bus_read(HUB_CHANNEL, ADDRESS, MODE1, &mode, 1);
    return err != ESP_OK ? err : (mode & ~MODE1_RESTART) == MODE1_RUN ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}

static void put(uint8_t *channel, float duty)
{
    const int counts = lroundf(duty * 40.96f);
    channel[0] = 0;
    channel[1] = counts >= 4096 ? FULL : 0;
    channel[2] = counts > 0 && counts < 4096 ? counts & 0xFF : 0;
    channel[3] = counts <= 0 ? FULL : counts < 4096 ? counts >> 8 : 0;
}

esp_err_t motor_output_driver_write(const float duty[MOTOR_OUTPUT_COUNT])
{
    uint8_t data[1 + 4 * CHANNELS] = {CHANNEL0};
    bool on = false;
    for (int i = 0; i < MOTOR_OUTPUT_COUNT; i++) {
        put(&data[1 + 4 * s_forward[i]], duty[i]);
        put(&data[1 + 4 * s_backward[i]], -duty[i]);
        on |= duty[i] != 0;
    }
    if (!on) off(NULL);
    esp_err_t err = motor_bus_out_write(HUB_CHANNEL, ADDRESS, data, sizeof data);
    if (err != ESP_OK) err = motor_bus_out_write(HUB_CHANNEL, ADDRESS, data, sizeof data); /* one disturbed byte must not end a run */
    if (err != ESP_OK) {
        off(NULL);
        return err;
    }
    if (on) {
        esp_timer_stop(s_limit);
        err = esp_timer_start_once(s_limit, OFF_AFTER_US);
        gpio_set_level(OUTPUT_ENABLE, err == ESP_OK ? 0 : 1);
    }
    return err;
}

void motor_output_driver_close(void) { off(NULL); }

/* The linker puts this before the crash handler of ESP-IDF. It writes the crash report for seconds, and no timer runs in this time. */
void __real_esp_panic_handler(panic_info_t *info);
void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t *info)
{
    gpio_ll_set_level(&GPIO, OUTPUT_ENABLE, 1); /* the flash can be off, so no function of the driver */
    __real_esp_panic_handler(info);
}
