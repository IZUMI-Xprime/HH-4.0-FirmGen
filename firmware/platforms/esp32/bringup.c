/* Carrier-safe idle initialization. No diagnostic blinking or servo PWM. */
#include "bringup.h"
#include <stdint.h>
#include "app_config.h"
#include "board_pins.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "sdkconfig.h"
#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hand_core.h"
#include "hand_protocol.h"
#include "hand_adc.h"
#include "hand_pwm.h"
#include "esp_task_wdt.h"

#if !defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG) || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#error "Carrier requires USB-Serial/JTAG console."
#endif

void bringup_run(void)
{
    esp_log_level_set("*", ESP_LOG_NONE);
    const gpio_num_t inputs[APP_INPUT_COUNT] = APP_INPUT_GPIOS;
    const gpio_num_t servos[APP_INPUT_COUNT] = APP_SERVO_GPIOS;
    uint64_t input_mask = 0U;
    uint64_t servo_mask = 0U;
    for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
    {
        input_mask |= UINT64_C(1) << inputs[index];
        servo_mask |= UINT64_C(1) << servos[index];
    }
    gpio_config_t config = {
        .pin_bit_mask = servo_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE
    };
    esp_err_t status = gpio_config(&config);
    if (status != ESP_OK)
    {
        return;
    }
    config.pin_bit_mask = input_mask;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    status = gpio_config(&config);
    if (status != ESP_OK)
    {
        return;
    }
    status = gpio_set_level(APP_LED_GPIO, 0U);
    if (status != ESP_OK)
    {
        return;
    }
    config.pin_bit_mask = UINT64_C(1) << APP_LED_GPIO;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    status = gpio_config(&config);
    if (status != ESP_OK)
    {
        return;
    }
    usb_serial_jtag_driver_config_t usb = {
        .tx_buffer_size = 8192U,
        .rx_buffer_size = 4096U
    };
    status = usb_serial_jtag_driver_install(&usb);
    if (status != ESP_OK)
    {
        return;
    }
    const esp_task_wdt_config_t watchdog = {
        .timeout_ms = 5000U, .idle_core_mask = 0U, .trigger_panic = true
    };
    status = esp_task_wdt_init(&watchdog);
    if (status == ESP_ERR_INVALID_STATE)
    {
        status = esp_task_wdt_reconfigure(&watchdog);
    }
    if (status != ESP_OK)
    {
        return;
    }
    status = esp_task_wdt_add(NULL);
    if (status != ESP_OK)
    {
        return;
    }
    const bool adc_ready = hand_adc_init();
    hand_core_t hand;
    hand_core_init(&hand, (uint32_t)((uint64_t)esp_timer_get_time() / 1000U));
    hand_protocol_bind(&hand);
    uint32_t last_telemetry_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
    uint32_t last_control_ms = last_telemetry_ms;
    static char line[769];
    static char response[8192];
    size_t used = 0U;
    size_t sent = 0U;
    size_t response_size = 0U;
    bool overflow = false;
    TickType_t last_tick = xTaskGetTickCount();
    const TickType_t period_ticks = pdMS_TO_TICKS(APP_CONTROL_PERIOD_MS);
    if (period_ticks == 0U)
    {
        return;
    }
    for (;;)
    {
        const uint32_t now_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
        bool low[APP_INPUT_COUNT];
        for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
        {
            low[index] = gpio_get_level(inputs[index]) == 0;
        }
        hand_core_inputs(&hand, low, now_ms);
        for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
        {
            uint16_t raw_adc = 0U;
            float current_a = 0.0F;
            const bool valid = adc_ready && hand_adc_sample(index, &raw_adc, &current_a);
            hand_core_current(&hand, index, current_a, valid, now_ms);
        }
        hand_core_camera_watchdog(&hand, now_ms);
        hand_core_step(&hand, (uint32_t)(now_ms - last_control_ms));
        last_control_ms = now_ms;
        if (hand.gesture_playing)
        {
            bool moving = false;
            bool interrupted = false;
            for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
            {
                const hand_finger_t *finger = &hand.fingers[index];
                moving = moving || (finger->available && finger->moving);
                interrupted = interrupted || (finger->available &&
                    (finger->fault || !finger->enabled || finger->limit));
            }
            if (interrupted || (!moving && ((uint32_t)(now_ms - hand.gesture_start_ms) >= 700U)))
            {
                hand.gesture_playing = false;
                hand.active_gesture[0] = '\0';
                if (interrupted)
                {
                    for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
                    {
                        hand.fingers[index].moving = false;
                        hand.fingers[index].target_deg = hand.fingers[index].commanded_deg;
                    }
                }
            }
        }
        bool has_fault = false;
        for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
        {
            has_fault = has_fault || (hand.fingers[index].available && hand.fingers[index].fault);
        }
        uint32_t led_level = 0U;
        if (hand.estop)
        {
            led_level = (now_ms / 100U) % 2U;
        }
        else if (has_fault || hand.camera_lost)
        {
            led_level = (now_ms / 500U) % 2U;
        }
        else if (hand.mode != HAND_SAFE)
        {
            led_level = 1U;
        }
        if (gpio_set_level(APP_LED_GPIO, led_level) != ESP_OK)
        {
            hand_core_estop(&hand);
        }
        for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
        {
            if (!hand_pwm_apply(index, hand.fingers[index].commanded_deg,
                                hand.fingers[index].relaxed || !hand.fingers[index].available))
            {
                hand.fingers[index].fault = true;
                hand.fingers[index].enabled = false;
                hand.fingers[index].relaxed = true;
                hand.fingers[index].moving = false;
                hand.fingers[index].target_deg = hand.fingers[index].commanded_deg;
            }
        }
        if (sent < response_size)
        {
            const int written = usb_serial_jtag_write_bytes(response + sent, response_size - sent, 0);
            if (written > 0)
            {
                sent += (size_t)written;
            }
        }
        else
        {
            /* Bounded byte budget prevents an incoming flood starving input polling. */
            for (uint32_t budget = 0U; budget < 128U; ++budget)
            {
                char byte;
                const int received = usb_serial_jtag_read_bytes(&byte, 1U, 0);
                if (received != 1)
                {
                    break;
                }
                if (byte == '\n')
                {
                    line[used] = '\0';
                    if (overflow)
                    {
                        /* Trigger bounded parser overflow response after full frame drain. */
                        static char oversized[770];
                        for (size_t index = 0U; index < sizeof(oversized) - 1U; ++index)
                        {
                            oversized[index] = ' ';
                        }
                        oversized[sizeof(oversized) - 1U] = '\0';
                        response_size = hand_protocol_reply(oversized, response, sizeof(response), now_ms);
                    }
                    else
                    {
                        response_size = hand_protocol_reply(line, response, sizeof(response), now_ms);
                    }
                    used = 0U;
                    overflow = false;
                    sent = 0U;
                    break;
                }
                if (used < sizeof(line) - 1U)
                {
                    line[used++] = byte;
                }
                else
                {
                    overflow = true;
                }
            }
        }
        if ((sent >= response_size) &&
            (hand.status_requested || ((uint32_t)(now_ms - last_telemetry_ms) >= APP_TELEMETRY_PERIOD_MS)))
        {
            response_size = hand_protocol_telemetry(response, sizeof(response), now_ms);
            hand.status_requested = false;
            sent = 0U;
            last_telemetry_ms = now_ms;
        }
        status = esp_task_wdt_reset();
        if (status != ESP_OK)
        {
            return;
        }
        /* Skip missed releases instead of processing stale catch-up control ticks. */
        if ((TickType_t)(xTaskGetTickCount() - last_tick) >= period_ticks)
        {
            last_tick = xTaskGetTickCount();
        }
        (void)xTaskDelayUntil(&last_tick, period_ticks);
    }
}
