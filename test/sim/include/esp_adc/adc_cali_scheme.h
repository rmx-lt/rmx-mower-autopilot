#pragma once
#include "esp_err.h"
typedef struct sim_cali *adc_cali_handle_t;
typedef struct { int unit_id, chan, atten, bitwidth; } adc_cali_curve_fitting_config_t;
esp_err_t adc_cali_create_scheme_curve_fitting(const adc_cali_curve_fitting_config_t *config, adc_cali_handle_t *out);
esp_err_t adc_cali_raw_to_voltage(adc_cali_handle_t handle, int raw, int *mv);
