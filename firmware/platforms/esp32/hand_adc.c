/* Owns ADC1 and per-channel eFuse curve calibration for carrier current sensing. */
#include "hand_adc.h"
#include <stddef.h>
#include "app_config.h"
#include "hand_current.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"

static adc_oneshot_unit_handle_t adc_unit;
static adc_cali_handle_t calibration[APP_INPUT_COUNT];
static hand_current_filter_t filters[APP_INPUT_COUNT];
static const gpio_num_t current_pins[APP_INPUT_COUNT] = APP_CURRENT_GPIOS;
static const adc_channel_t channels[APP_INPUT_COUNT] = {
    ADC_CHANNEL_3, ADC_CHANNEL_4, ADC_CHANNEL_5, ADC_CHANNEL_2, ADC_CHANNEL_1
};
static bool attempted;
static bool ready;

bool hand_adc_init(void)
{
    if (attempted)
    {
        return ready;
    }
    attempted = true;
    const adc_oneshot_unit_init_cfg_t unit_config = {.unit_id = ADC_UNIT_1};
    if (adc_oneshot_new_unit(&unit_config, &adc_unit) != ESP_OK)
    {
        return false;
    }
    const adc_oneshot_chan_cfg_t channel_config = {
        .atten = ADC_ATTEN_DB_6, .bitwidth = ADC_BITWIDTH_12
    };
    for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
    {
        if (adc_oneshot_config_channel(adc_unit, channels[index], &channel_config) != ESP_OK)
        {
            return false;
        }
        const adc_cali_curve_fitting_config_t config = {
            .unit_id = ADC_UNIT_1, .chan = channels[index],
            .atten = ADC_ATTEN_DB_6, .bitwidth = ADC_BITWIDTH_12
        };
        if (adc_cali_create_scheme_curve_fitting(&config, &calibration[index]) != ESP_OK)
        {
            return false;
        }
        if ((gpio_pullup_dis(current_pins[index]) != ESP_OK) ||
            (gpio_pulldown_en(current_pins[index]) != ESP_OK))
        {
            return false;
        }
    }
    ready = true;
    return true;
}

bool hand_adc_sample(uint32_t index, uint16_t *raw_adc, float *current_a)
{
    if (!ready || (index >= APP_INPUT_COUNT) || (raw_adc == NULL) || (current_a == NULL))
    {
        return false;
    }
    int samples_mv[4];
    for (uint32_t sample = 0U; sample < 4U; ++sample)
    {
        int raw;
        if (adc_oneshot_read(adc_unit, channels[index], &raw) != ESP_OK)
        {
            return false;
        }
        if (adc_cali_raw_to_voltage(calibration[index], raw, &samples_mv[sample]) != ESP_OK)
        {
            return false;
        }
        if (samples_mv[sample] < 0)
        {
            samples_mv[sample] = 0;
        }
        else if (samples_mv[sample] > 1900)
        {
            samples_mv[sample] = 1900;
        }
    }
    return hand_current_sample(&filters[index], samples_mv, 0.0F, 1.0F, raw_adc, current_a);
}
