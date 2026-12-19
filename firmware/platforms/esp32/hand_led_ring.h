/* WS2812B 16-LED addressable RGB ring driver on APP_LED_GPIO using ESP-IDF RMT. */
#ifndef HAND_LED_RING_H
#define HAND_LED_RING_H
#include <stdbool.h>
#include <stdint.h>
#include "hand_core.h"

/**
 * @brief Initializes RMT TX channel and GRB bytes encoder on APP_LED_GPIO.
 * @return True on success; false if RMT setup fails.
 */
bool hand_led_ring_init(void);

/**
 * @brief Renders and transmits the 16-LED ring frame at bounded ~30 Hz refresh.
 * @param[in] hand Current controller state (for status pattern and LED settings).
 * @param[in] has_fault True if any available finger has a latched fault.
 * @param[in] now_ms Wrapping millisecond timestamp.
 */
void hand_led_ring_update(const hand_core_t *hand, bool has_fault, uint32_t now_ms);

#endif /* HAND_LED_RING_H */
