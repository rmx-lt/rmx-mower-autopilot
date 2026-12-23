#pragma once
#include "esp_err.h"
typedef struct sim_adc *adc_oneshot_unit_handle_t;
typedef struct { int unit_id; } adc_oneshot_unit_init_cfg_t;
typedef struct { int atten, bitwidth; } adc_oneshot_chan_cfg_t;
#define ADC_UNIT_1 0
#define ADC_CHANNEL_4 4
#define ADC_ATTEN_DB_12 3
#define ADC_BITWIDTH_DEFAULT 0
esp_err_t adc_oneshot_new_unit(const adc_oneshot_unit_init_cfg_t *config, adc_oneshot_unit_handle_t *out);
esp_err_t adc_oneshot_config_channel(adc_oneshot_unit_handle_t unit, int channel, const adc_oneshot_chan_cfg_t *config);
esp_err_t adc_oneshot_read(adc_oneshot_unit_handle_t unit, int channel, int *raw);
