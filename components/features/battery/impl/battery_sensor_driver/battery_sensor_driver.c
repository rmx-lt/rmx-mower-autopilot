#include <stddef.h>
#include "battery_sensor_driver.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"

#define CHANNEL ADC_CHANNEL_4 /* GPIO20 */
#define SAMPLES 64

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t s_calibration;

esp_err_t battery_sensor_driver_open(void)
{
    if (s_calibration) return ESP_OK;
    esp_err_t err = ESP_OK;
    if (!s_unit) err = adc_oneshot_new_unit(&(adc_oneshot_unit_init_cfg_t){.unit_id = ADC_UNIT_1}, &s_unit);
    if (err != ESP_OK) return err;
    const adc_oneshot_chan_cfg_t channel = {.atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    err = adc_oneshot_config_channel(s_unit, CHANNEL, &channel);
    if (err != ESP_OK) return err;
    const adc_cali_curve_fitting_config_t curve = {
        .unit_id = ADC_UNIT_1, .chan = CHANNEL, .atten = ADC_ATTEN_DB_12, .bitwidth = ADC_BITWIDTH_DEFAULT};
    return adc_cali_create_scheme_curve_fitting(&curve, &s_calibration);
}

esp_err_t battery_sensor_driver_read(float *pin_volts)
{
    int sum = 0;
    for (int i = 0; i < SAMPLES; i++) {
        int raw;
        esp_err_t err = adc_oneshot_read(s_unit, CHANNEL, &raw);
        if (err != ESP_OK) return err;
        sum += raw;
    }
    int mv;
    esp_err_t err = adc_cali_raw_to_voltage(s_calibration, (sum + SAMPLES / 2) / SAMPLES, &mv);
    if (err == ESP_OK) *pin_volts = mv / 1000.0f;
    return err;
}
