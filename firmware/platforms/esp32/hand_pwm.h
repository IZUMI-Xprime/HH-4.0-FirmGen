/* Exclusive LEDC servo output adapter; lazy attachment preserves SAFE boot. */
#ifndef HAND_PWM_H
#define HAND_PWM_H
#include <stdbool.h>
#include <stdint.h>
/**
 * @brief Applies a servo reference or suppresses pulses for one channel.
 * @param[in] index Zero-based finger 0..4, mapped only to carrier servo pads.
 * @param[in] position_deg Finite open-loop reference 0..180 degrees.
 * @param[in] relaxed True stops an attached LEDC channel at idle LOW; false
 * lazily initializes 50 Hz/14-bit PWM and applies 500..2500 microsecond pulses.
 * @return True on success; false for invalid arguments or any SDK failure.
 * @note Call from a single task. SDK may allocate on first timer/channel setup,
 * not on ordinary updates. A failure attempts idle LOW and remains an error.
 * Holding is requested with relaxed=false even when controller enabled=false.
 */
bool hand_pwm_apply(uint32_t index, float position_deg, bool relaxed);
#endif /* HAND_PWM_H */
