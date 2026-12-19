/* Non-blocking RMT WS2812B (GRB) driver for 16-LED round ring on GPIO23. */
#include "hand_led_ring.h"
#include <string.h>
#include "app_config.h"
#include "driver/rmt_tx.h"
#include "driver/rmt_encoder.h"
#include "esp_err.h"

#define RING_COUNT APP_RING_LED_COUNT
#define RING_RES_HZ (10000000U) /* 0.1 us per tick */
#define RING_REFRESH_MS (30U)

static rmt_channel_handle_t led_chan;
static rmt_encoder_handle_t led_encoder;
static uint8_t grb_frame[RING_COUNT * 3U];
static uint8_t last_frame[RING_COUNT * 3U];
static bool led_ready;
static bool frame_sent;
static uint32_t last_tx_ms;

static uint8_t scale_u8(uint8_t value, uint8_t brightness)
{
    return (uint8_t)(((uint32_t)value * (uint32_t)brightness + 127U) / 255U);
}

static void set_px(uint32_t index, uint8_t r, uint8_t g, uint8_t b, uint8_t brightness)
{
    if (index >= RING_COUNT)
    {
        return;
    }
    grb_frame[index * 3U + 0U] = scale_u8(g, brightness);
    grb_frame[index * 3U + 1U] = scale_u8(r, brightness);
    grb_frame[index * 3U + 2U] = scale_u8(b, brightness);
}

static void hsv_to_rgb(uint8_t hue, uint8_t *r, uint8_t *g, uint8_t *b)
{
    const uint8_t region = (uint8_t)(hue / 43U);
    const uint8_t rem = (uint8_t)((hue - (region * 43U)) * 6U);
    const uint8_t q = (uint8_t)(255U - rem);
    switch (region)
    {
    case 0U: *r = 255U; *g = rem;  *b = 0U;   break;
    case 1U: *r = q;    *g = 255U; *b = 0U;   break;
    case 2U: *r = 0U;   *g = 255U; *b = rem;  break;
    case 3U: *r = 0U;   *g = q;    *b = 255U; break;
    case 4U: *r = rem;  *g = 0U;   *b = 255U; break;
    default: *r = 255U; *g = 0U;   *b = q;    break;
    }
}

bool hand_led_ring_init(void)
{
    if (led_ready)
    {
        return true;
    }
    const rmt_tx_channel_config_t tx_cfg = {
        .gpio_num = (gpio_num_t)APP_LED_GPIO,
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .resolution_hz = RING_RES_HZ,
        .mem_block_symbols = 64U,
        .trans_queue_depth = 2U,
        .intr_priority = 0,
    };
    if (rmt_new_tx_channel(&tx_cfg, &led_chan) != ESP_OK)
    {
        return false;
    }
    const rmt_bytes_encoder_config_t enc_cfg = {
        .bit0 = { .level0 = 1, .duration0 = 3, .level1 = 0, .duration1 = 9 },
        .bit1 = { .level0 = 1, .duration0 = 9, .level1 = 0, .duration1 = 3 },
        .flags = { .msb_first = 1 },
    };
    if (rmt_new_bytes_encoder(&enc_cfg, &led_encoder) != ESP_OK)
    {
        return false;
    }
    if (rmt_enable(led_chan) != ESP_OK)
    {
        return false;
    }
    memset(grb_frame, 0, sizeof(grb_frame));
    memset(last_frame, 0xFF, sizeof(last_frame));
    frame_sent = false;
    led_ready = true;
    return true;
}

void hand_led_ring_update(const hand_core_t *hand, bool has_fault, uint32_t now_ms)
{
    if (!led_ready || (hand == NULL))
    {
        return;
    }
    if (frame_sent && ((uint32_t)(now_ms - last_tx_ms) < RING_REFRESH_MS))
    {
        return;
    }
    const hand_led_ring_t *cfg = &hand->led_ring;
    memset(grb_frame, 0, sizeof(grb_frame));

    if (!cfg->enabled || (cfg->pattern == HAND_LED_OFF) || (cfg->brightness == 0U))
    {
        /* Leave all pixels zero (OFF). */
    }
    else if (cfg->pattern == HAND_LED_SOLID)
    {
        for (uint32_t i = 0U; i < RING_COUNT; ++i)
        {
            set_px(i, cfg->r, cfg->g, cfg->b, cfg->brightness);
        }
    }
    else if (cfg->pattern == HAND_LED_RAINBOW)
    {
        const uint8_t shift = (uint8_t)((now_ms / 18U) & 0xFFU);
        for (uint32_t i = 0U; i < RING_COUNT; ++i)
        {
            uint8_t r = 0U, g = 0U, b = 0U;
            hsv_to_rgb((uint8_t)(shift + (i * 256U) / RING_COUNT), &r, &g, &b);
            set_px(i, r, g, b, cfg->brightness);
        }
    }
    else if (cfg->pattern == HAND_LED_CHASE)
    {
        const uint32_t head = (now_ms / 70U) % RING_COUNT;
        for (uint32_t tail = 0U; tail < 5U; ++tail)
        {
            const uint32_t idx = (head + RING_COUNT - tail) % RING_COUNT;
            const uint8_t fade = (uint8_t)((cfg->brightness * (5U - tail)) / 5U);
            set_px(idx, cfg->r, cfg->g, cfg->b, fade);
        }
    }
    else if (cfg->pattern == HAND_LED_PULSE)
    {
        const uint32_t phase = (now_ms / 8U) % 512U;
        const uint32_t tri = phase < 256U ? phase : (511U - phase);
        const uint8_t scaled = (uint8_t)(((uint32_t)cfg->brightness * (tri + 16U)) / 271U);
        for (uint32_t i = 0U; i < RING_COUNT; ++i)
        {
            set_px(i, cfg->r, cfg->g, cfg->b, scaled);
        }
    }
    else /* HAND_LED_STATUS — reversed per-gripper LED map (1-based -> 0-based):
          * G1 (Thumb):  LED 14,15     -> {13, 14}
          * G2 (Index):  LED 10,11,12  -> {9, 10, 11}
          * G3 (Middle): LED 7,8,9     -> {6, 7, 8}
          * G4 (Ring):   LED 4,5       -> {3, 4}
          * G5 (Little): LED 2,3       -> {1, 2}
          * Spacers:     LED 1,6,13,16 -> {0, 5, 12, 15} (unlit) */
    {
        static const uint8_t gripper_leds[HAND_FINGERS][3] = {
            {13U, 14U, 0xFFU},
            {9U, 10U, 11U},
            {6U, 7U, 8U},
            {3U, 4U, 0xFFU},
            {1U, 2U, 0xFFU},
        };
        if (hand->estop)
        {
            if (((now_ms / 120U) % 2U) == 0U)
            {
                for (uint32_t g = 0U; g < HAND_FINGERS; ++g)
                {
                    for (uint32_t s = 0U; s < 3U; ++s)
                    {
                        if (gripper_leds[g][s] != 0xFFU)
                        {
                            set_px(gripper_leds[g][s], 255U, 0U, 0U, cfg->brightness);
                        }
                    }
                }
            }
        }
        else
        {
            const bool blink_on = ((now_ms / 300U) % 2U) == 0U;
            for (uint32_t g = 0U; g < HAND_FINGERS; ++g)
            {
                const hand_finger_t *f = &hand->fingers[g];
                uint8_t r = 0U, gr = 0U, b = 0U;
                if (!f->available)
                {
                    continue;
                }
                else if (f->fault)
                {
                    if (!blink_on) { continue; }
                    r = 255U; gr = 0U; b = 0U;
                }
                else if (f->warning)
                {
                    r = 255U; gr = 200U; b = 0U;
                }
                else if (f->contact)
                {
                    r = 255U; gr = 120U; b = 0U;
                }
                else if (f->enabled && !f->relaxed && f->moving)
                {
                    r = 0U; gr = 170U; b = 255U;
                }
                else if (f->enabled && !f->relaxed)
                {
                    r = 0U; gr = 220U; b = 80U;
                }
                else
                {
                    r = 0U; gr = 70U; b = 220U;
                }
                for (uint32_t s = 0U; s < 3U; ++s)
                {
                    if (gripper_leds[g][s] != 0xFFU)
                    {
                        set_px(gripper_leds[g][s], r, gr, b, cfg->brightness);
                    }
                }
            }
        }
        (void)has_fault;
    }

    if (frame_sent && (memcmp(grb_frame, last_frame, sizeof(grb_frame)) == 0))
    {
        return;
    }
    if (rmt_tx_wait_all_done(led_chan, 5) != ESP_OK)
    {
        return;
    }
    const rmt_transmit_config_t tx = { .loop_count = 0, .flags = { .eot_level = 0, .queue_nonblocking = 1 } };
    if (rmt_transmit(led_chan, led_encoder, grb_frame, sizeof(grb_frame), &tx) == ESP_OK)
    {
        memcpy(last_frame, grb_frame, sizeof(last_frame));
        last_tx_ms = now_ms;
        frame_sent = true;
    }
}
