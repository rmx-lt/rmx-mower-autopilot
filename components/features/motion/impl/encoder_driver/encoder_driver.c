#include <stdbool.h>
#include "encoder_driver.h"
#include "motor_bus.h"

#define RAW_ANGLE 0x0C
#define SHAFTS 3

static const struct {
    motor_bus_chip_t chip;
    bool counts_down; /* when the shaft turns forward */
} s_encoder[SHAFTS] = {{MOTOR_BUS_LEFT, false}, {MOTOR_BUS_RIGHT, true}, {MOTOR_BUS_BLADE, true}};

esp_err_t encoder_driver_open(void)
{
    esp_err_t err = motor_bus_open();
    uint16_t angle;
    for (unsigned i = 0; err == ESP_OK && i < SHAFTS; i++) err = encoder_driver_read(i, &angle);
    return err;
}

esp_err_t encoder_driver_read(unsigned shaft, uint16_t *angle)
{
    uint8_t raw[2];
    esp_err_t err = motor_bus_read(s_encoder[shaft].chip, RAW_ANGLE, raw, sizeof raw);
    if (err != ESP_OK) return err;
    const uint16_t counts = (raw[0] & 0x0F) << 8 | raw[1];
    *angle = (s_encoder[shaft].counts_down ? 4096 - counts : counts) & 4095;
    return ESP_OK;
}
