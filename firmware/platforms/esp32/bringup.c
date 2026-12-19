/* Carrier-safe idle initialization. No diagnostic blinking or servo PWM. */
#include "bringup.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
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
#include "hand_network.h"
#include "hand_tcp.h"
#include "ndjson_frame.h"
#include "reply_queue.h"
#include "esp_task_wdt.h"

#if !defined(CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG) || !CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG
#error "Carrier requires USB-Serial/JTAG console."
#endif

/* Startup failure is fatal to command admission; report once over bounded USB TX.
 * If the USB driver itself is unavailable, the configured console is a fallback.
 */
static void hand_startup_error(const char *operation)
{
    char frame[192];
    const int length = snprintf(frame, sizeof(frame),
        "{\"type\":\"error\",\"id\":null,\"code\":\"NOT_READY\",\"stage\":\"startup\",\"operation\":\"%s\"}\n", operation);
    if ((length > 0) && ((size_t)length < sizeof(frame)))
    {
        if (usb_serial_jtag_is_driver_installed())
        {
            size_t sent = 0U;
            for (unsigned attempt = 0U; (attempt < 4U) && (sent < (size_t)length); ++attempt)
            {
                const int written = usb_serial_jtag_write_bytes(frame + sent, (size_t)length - sent, pdMS_TO_TICKS(25U));
                if (written > 0)
                {
                    sent += (size_t)written;
                }
            }
        }
        else
        {
            const size_t written = fwrite(frame, 1U, (size_t)length, stdout);
            if (written == (size_t)length)
            {
                (void)fflush(stdout);
            }
        }
    }
}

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
        hand_startup_error("peripheral_setup");
        return;
    }
    config.pin_bit_mask = input_mask;
    config.pull_up_en = GPIO_PULLUP_ENABLE;
    status = gpio_config(&config);
    if (status != ESP_OK)
    {
        hand_startup_error("peripheral_setup");
        return;
    }
    status = gpio_set_level(APP_LED_GPIO, 0U);
    if (status != ESP_OK)
    {
        hand_startup_error("peripheral_setup");
        return;
    }
    config.pin_bit_mask = UINT64_C(1) << APP_LED_GPIO;
    config.mode = GPIO_MODE_OUTPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    status = gpio_config(&config);
    if (status != ESP_OK)
    {
        hand_startup_error("peripheral_setup");
        return;
    }
    usb_serial_jtag_driver_config_t usb = {
        .tx_buffer_size = 8192U,
        .rx_buffer_size = 4096U
    };
    status = usb_serial_jtag_driver_install(&usb);
    if (status != ESP_OK)
    {
        hand_startup_error("peripheral_setup");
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
        hand_startup_error("peripheral_setup");
        return;
    }
    const bool pwm_ready = hand_pwm_init();
    if (!pwm_ready)
    {
        hand_startup_error("hand_pwm_init");
        /* Never enter command processing with partially prepared PWM resources. */
        for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
        {
            const bool stopped = hand_pwm_apply(index, 0.0F, true);
            if (!stopped)
            {
                /* Restore the entire servo group to input if LEDC stop failed. */
                config.pin_bit_mask = servo_mask;
                config.mode = GPIO_MODE_INPUT;
                config.pull_up_en = GPIO_PULLUP_DISABLE;
                const esp_err_t released = gpio_config(&config);
                if (released != ESP_OK)
                {
                    return;
                }
                break;
            }
        }
        return;
    }
    const bool adc_ready = hand_adc_init();
    if (!adc_ready)
    {
        hand_startup_error("hand_adc_init");
        return;
    }
    if (!hand_network_start())
    {
        hand_startup_error("optional_wifi_setup");
    }
    hand_core_t hand;
    hand_core_init(&hand, (uint32_t)((uint64_t)esp_timer_get_time() / 1000U));
    hand_protocol_bind(&hand);
    uint32_t last_telemetry_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
    uint32_t last_control_ms = last_telemetry_ms;
    static ndjson_frame_t usb_collector;
    ndjson_frame_reset(&usb_collector);
    static char overflow_line[770];
    static reply_queue_t usb_replies, tcp_replies;
    reply_queue_reset(&usb_replies, 0U);
    reply_queue_reset(&tcp_replies, 0U);
    static char response[8192];
    static char tcp_line[770];
    static char tcp_response[8192];
    static char reply_scratch[8192];
    bool usb_overflow = false;
    uint32_t usb_rejected = 0U;
    uint32_t tcp_owner_session = 0U;
    bool tcp_has_control = false;
    size_t sent = 0U;
    size_t response_size = 0U;
    TickType_t last_tick = xTaskGetTickCount();
    const TickType_t period_ticks = pdMS_TO_TICKS(APP_CONTROL_PERIOD_MS);
    if (period_ticks == 0U)
    {
        hand_startup_error("control_tick_resolution");
        return;
    }
    status = esp_task_wdt_add(NULL);
    if (status != ESP_OK)
    {
        hand_startup_error("watchdog_subscribe");
        return;
    }
    for (;;)
    {
        const uint32_t now_ms = (uint32_t)((uint64_t)esp_timer_get_time() / 1000U);
        bool tcp_active = false;
        const uint32_t current_session = hand_tcp_session(&tcp_active);
        if (tcp_has_control && (!tcp_active || current_session != tcp_owner_session))
        {
            /* Conservative whole-hand hold/disable on loss of any TCP command session. */
            if (hand.gesture_playing)
            {
                memcpy(hand.gesture_cancel_reason, "disconnect", 11U);
            }
            hand.gesture_playing = false;
            hand.active_gesture[0] = '\0';
            hand.mode = HAND_SAFE;
            for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
            {
                hand_finger_t *finger = &hand.fingers[index];
                finger->enabled = false;
                finger->moving = false;
                finger->target_deg = finger->commanded_deg;
                finger->trajectory.velocity_deg_s = 0.0F;
                finger->trajectory.acceleration_deg_s2 = 0.0F;
                finger->gesture_speed_deg_s = 0.0F;
            }
            tcp_has_control = false;
        }
        if (tcp_replies.session != current_session || !tcp_active)
        {
            reply_queue_reset(&tcp_replies, current_session);
        }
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
            if (valid)
            {
                hand.fingers[index].raw_adc = raw_adc;
                hand.fingers[index].sample_ms = now_ms;
                hand.fingers[index].has_sample = true;
                hand.fingers[index].shunt_voltage = (float)raw_adc / 4095.0F * 1.9F;
                /* Default zero-offset/unit-gain calibration, matching the ADC adapter. */
                hand.fingers[index].filtered_adc = current_a * 0.56583124F / 1.9F * 4095.0F;
            }
        }
        hand_core_camera_watchdog(&hand, now_ms);
        hand_core_step(&hand, (uint32_t)(now_ms - last_control_ms));
        last_control_ms = now_ms;
        if (hand.gesture_playing)
        {
            /* Gesture playback uses the ordinary rate-limited trajectories and
             * reports completion only after the 700 ms minimum duration. */
            bool moving = false;
            bool interrupted = false;
            for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
            {
                const hand_finger_t *finger = &hand.fingers[index];
                if (!finger->available)
                {
                    continue;
                }
                moving = moving || finger->moving;
                interrupted = interrupted || finger->fault || !finger->enabled || finger->relaxed || finger->limit;
            }
            if (interrupted)
            {
                if (hand.gesture_cancel_reason[0] == '\0')
                {
                    memcpy(hand.gesture_cancel_reason, "fault", 6U);
                }
                hand.gesture_playing = false;
                hand.active_gesture[0] = '\0';
                for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
                {
                    hand_finger_t *finger = &hand.fingers[index];
                    finger->gesture_speed_deg_s = 0.0F;
                    finger->moving = false;
                    finger->target_deg = finger->commanded_deg;
                }
            }
            else if (!moving && ((uint32_t)(now_ms - hand.gesture_start_ms) >= 700U))
            {
                hand.gesture_playing = false;
                for (uint32_t index = 0U; index < APP_INPUT_COUNT; ++index)
                {
                    hand.fingers[index].gesture_speed_deg_s = 0.0F;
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
        size_t queued_length = 0U;
        const char *queued = reply_queue_peek(&tcp_replies, &queued_length);
        if (queued != NULL && hand_tcp_publish_session(queued, queued_length, tcp_replies.session))
        {
            (void)reply_queue_advance(&tcp_replies, queued_length);
        }
        uint32_t request_session = 0U;
        if (hand_tcp_request(tcp_line, &request_session))
        {
            tcp_has_control = true;
            tcp_owner_session = request_session;
            if (request_session == tcp_replies.session)
            {
                const bool room = reply_queue_room(&tcp_replies, false);
                /* Saturation is a fail-closed session fault. Reserve capacity is
                 * used for BUSY/safety replies; exhausted reserve latches ESTOP. */
                if (!reply_queue_room(&tcp_replies, true))
                {
                    hand_core_estop(&hand);
                    hand_tcp_abort(request_session);
                }
                else
                {
                    const size_t length = hand_protocol_reply_admitted(tcp_line, tcp_response,
                        sizeof(tcp_response), now_ms, room);
                    if (!reply_queue_push(&tcp_replies, tcp_response, length, request_session, true))
                    {
                        hand_core_estop(&hand);
                        hand_tcp_abort(request_session);
                    }
                }
            }
        }
        hand_protocol_poll_events(now_ms);
        if (sent < response_size)
        {
            const int written = usb_serial_jtag_write_bytes(response + sent, response_size - sent, 0);
            if (written > 0)
            {
                sent += (size_t)written;
            }
        }
        /* RX is independent of TX: preserve a partial output frame, but never
         * prevent safety commands from being parsed while the host stops reading. */
        for (uint32_t budget = 0U; budget < 128U; ++budget)
        {
            unsigned char byte;
            if (usb_serial_jtag_read_bytes(&byte, 1U, 1U) != 1)
            {
                break;
            }
            const ndjson_result_t result = ndjson_frame_feed(&usb_collector, byte);
            if (result == NDJSON_MORE)
            {
                continue;
            }
            const char *request = usb_collector.line;
            if (result == NDJSON_TOO_LONG)
            {
                memset(overflow_line, ' ', sizeof(overflow_line) - 1U);
                overflow_line[sizeof(overflow_line) - 1U] = 0;
                request = overflow_line;
            }
            else if (result == NDJSON_INVALID)
            {
                request = "!";
            }
            if (usb_overflow || !reply_queue_room(&usb_replies, true))
            {
                hand_core_estop(&hand);
                usb_overflow = true;
                if (usb_rejected < UINT32_MAX)
                {
                    ++usb_rejected;
                }
            }
            else
            {
                const size_t length = hand_protocol_reply_admitted(request, reply_scratch,
                    sizeof(reply_scratch), now_ms, reply_queue_room(&usb_replies, false));
                if (!reply_queue_push(&usb_replies, reply_scratch, length, 0U, true))
                {
                    hand_core_estop(&hand);
                    usb_overflow = true;
                    if (usb_rejected < UINT32_MAX)
                    {
                        ++usb_rejected;
                    }
                }
            }
            break;
        }
        if (sent >= response_size)
        {
            const char *reply = reply_queue_peek(&usb_replies, &queued_length);
            if (reply != NULL)
            {
                memcpy(response, reply, queued_length);
                response_size = queued_length;
                sent = 0U;
                (void)reply_queue_advance(&usb_replies, queued_length);
            }
            else if (usb_overflow)
            {
                const int length = snprintf(response, sizeof(response),
                    "{\"type\":\"error\",\"id\":null,\"code\":\"QUEUE_OVERFLOW\",\"rejected\":%lu,\"estop\":true}\n",
                    (unsigned long)usb_rejected);
                if (length > 0 && (size_t)length < sizeof(response))
                {
                    response_size = (size_t)length;
                    sent = 0U;
                    usb_overflow = false;
                    usb_rejected = 0U;
                }
            }
        }
        /* TCP fanout must progress even when the USB host is not reading. */
        static char tcp_telemetry[8192];
        const size_t event_size = hand_protocol_event(tcp_telemetry, sizeof(tcp_telemetry), now_ms);
        if (event_size > 0U)
        {
            const bool tcp_queued = hand_tcp_publish_event(tcp_telemetry, event_size);
            (void)tcp_queued; /* Adapter accounts for connected-session event loss. */
            if (sent >= response_size)
            {
                memcpy(response, tcp_telemetry, event_size);
                response_size = event_size;
                sent = 0U;
            }
        }
        if (hand.status_requested || ((uint32_t)(now_ms - last_telemetry_ms) >= APP_TELEMETRY_PERIOD_MS))
        {
            const size_t telemetry_size = hand_protocol_telemetry(tcp_telemetry, sizeof(tcp_telemetry), now_ms);
            if (tcp_replies.count == 0U)
            {
                const bool tcp_queued = hand_tcp_publish(tcp_telemetry, telemetry_size);
                (void)tcp_queued; /* Coalesce telemetry if the bounded TCP mailbox is busy. */
            }
            if (sent >= response_size)
            {
                memcpy(response, tcp_telemetry, telemetry_size);
                response_size = telemetry_size;
                sent = 0U;
            }
            hand.status_requested = false;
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
