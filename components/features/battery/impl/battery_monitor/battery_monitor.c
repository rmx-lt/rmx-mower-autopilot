#include <math.h>
#include "battery.h"
#include "battery_level.h"
#include "battery_sensor_driver.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "storage_edit.h"
#include "storage_settings.h"

static battery_level_t s_battery;
static int64_t s_last_us;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* s_status */
static battery_status_t s_status;

esp_err_t battery_init(void)
{
    if (s_last_us) return ESP_OK;
    esp_err_t err = storage_edit_init();
    if (err == ESP_OK) err = storage_settings_init();
    if (err == ESP_OK) err = battery_sensor_driver_open();
    if (err != ESP_OK) return err;
    battery_level_start(&s_battery, storage_settings_get(SETTING_BATTERY_LEVEL));
    s_last_us = esp_timer_get_time();
    return ESP_OK;
}

esp_err_t battery_last_init(void) { return battery_init(); }

void battery_last_read(battery_status_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_status;
    portEXIT_CRITICAL(&s_lock);
}

esp_err_t battery_update(bool motors_on)
{
    float pin;
    battery_status_t status;
    esp_err_t err = battery_sensor_driver_read(&pin);
    if (err != ESP_OK) return err;
    const int64_t now = esp_timer_get_time();
    status.volts = pin * storage_settings_get(SETTING_BATTERY_SCALE);
    battery_level_update(&s_battery, status.volts, motors_on, (now - s_last_us) * 1e-6f);
    s_last_us = now;
    status.level = s_battery.level;
    status.state = status.level < storage_settings_get(SETTING_BATTERY_CRITICAL) ? BATTERY_CRITICAL
               : status.level < storage_settings_get(SETTING_BATTERY_WARN)     ? BATTERY_WARNING
                                                                             : BATTERY_OK;
    portENTER_CRITICAL(&s_lock);
    s_status = status;
    portEXIT_CRITICAL(&s_lock);
    /* Whole steps of 2 % keep the number of flash writes low. */
    if (!motors_on && fabsf(status.level - storage_settings_get(SETTING_BATTERY_LEVEL)) >= 2) {
        err = storage_edit_set(SETTING_BATTERY_LEVEL, status.level);
    }
    return err;
}
