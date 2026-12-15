#include <math.h>
#include "battery.h"
#include "battery_level.h"
#include "battery_sensor_driver.h"
#include "esp_timer.h"
#include "storage_edit.h"
#include "storage_settings.h"

static battery_level_t s_battery;
static int64_t s_last_us;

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

esp_err_t battery_update(bool motors_on, battery_status_t *out)
{
    float pin;
    esp_err_t err = battery_sensor_driver_read(&pin);
    if (err != ESP_OK) return err;
    const int64_t now = esp_timer_get_time();
    out->volts = pin * storage_settings_get(SETTING_BATTERY_SCALE);
    battery_level_update(&s_battery, out->volts, motors_on, (now - s_last_us) * 1e-6f);
    s_last_us = now;
    out->level = s_battery.level;
    out->state = out->level < storage_settings_get(SETTING_BATTERY_CRITICAL) ? BATTERY_CRITICAL
               : out->level < storage_settings_get(SETTING_BATTERY_WARN)     ? BATTERY_WARNING
                                                                             : BATTERY_OK;
    /* Whole steps of 2 % keep the number of flash writes low. */
    if (!motors_on && fabsf(out->level - storage_settings_get(SETTING_BATTERY_LEVEL)) >= 2) {
        err = storage_edit_set(SETTING_BATTERY_LEVEL, out->level);
    }
    return err;
}
