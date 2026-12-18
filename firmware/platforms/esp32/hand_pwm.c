/* Owns low-speed LEDC timer/channels for the five carrier servos only. */
#include "hand_pwm.h"
#include <math.h>
#include "app_config.h"
#include "driver/ledc.h"
#include "esp_err.h"

static const int servo_pins[APP_INPUT_COUNT] = APP_SERVO_GPIOS;
static bool timer_ready;
static bool channel_ready[APP_INPUT_COUNT];
static const float PWM_PERIOD_US = 20000.0F;
static const float PWM_COUNTS = 16384.0F;
static const float PWM_MIN_US = 500.0F;
static const float PWM_SPAN_US = 2000.0F;

/* Configure the shared low-speed timer once, before the control loop starts. */
static bool ensure_timer_ready(void)
{
    if (timer_ready)
    {
        return true;
    }
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE, .duty_resolution = LEDC_TIMER_14_BIT,
        .timer_num = LEDC_TIMER_0, .freq_hz = 50U, .clk_cfg = LEDC_AUTO_CLK
    };
    if (ledc_timer_config(&timer) != ESP_OK)
    {
        return false;
    }
    timer_ready = true;
    return true;
}

bool hand_pwm_init(void)
{
    if (!ensure_timer_ready())
    {
        return false;
    }
    for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
    {
        if (!channel_ready[index])
        {
            const ledc_channel_t channel = (ledc_channel_t)index;
            const ledc_channel_config_t config = {
                .gpio_num = servo_pins[index], .speed_mode = LEDC_LOW_SPEED_MODE,
                .channel = channel, .intr_type = LEDC_INTR_DISABLE,
                .timer_sel = LEDC_TIMER_0, .duty = 0U, .hpoint = 0
            };
            if (ledc_channel_config(&config) != ESP_OK)
            {
                return false;
            }
            channel_ready[index] = true;
            if (ledc_stop(LEDC_LOW_SPEED_MODE, channel, 0U) != ESP_OK)
            {
                return false;
            }
        }
    }
    return true;
}

bool hand_pwm_apply(uint32_t index, float position_deg, bool relaxed)
{
    if ((index >= APP_INPUT_COUNT) || !isfinite(position_deg) ||
        (position_deg < 0.0F) || (position_deg > 180.0F))
    {
        return false;
    }
    const ledc_channel_t channel = (ledc_channel_t)index;
    if (relaxed)
    {
        return !channel_ready[index] ||
            (ledc_stop(LEDC_LOW_SPEED_MODE, channel, 0U) == ESP_OK);
    }
    if (!timer_ready || !channel_ready[index])
    {
        return false;
    }
    const float pulse_us = PWM_MIN_US + position_deg / 180.0F * PWM_SPAN_US;
    const uint32_t duty = (uint32_t)(pulse_us / PWM_PERIOD_US * PWM_COUNTS + 0.5F);
    const esp_err_t status = ledc_set_duty(LEDC_LOW_SPEED_MODE, channel, duty);
    if ((status != ESP_OK) || (ledc_update_duty(LEDC_LOW_SPEED_MODE, channel) != ESP_OK))
    {
        const esp_err_t stopped = ledc_stop(LEDC_LOW_SPEED_MODE, channel, 0U);
        /* Failure stays visible regardless of whether pulse suppression succeeds. */
        if (stopped != ESP_OK)
        {
            return false;
        }
        return false;
    }
    return true;
}
