/* Exclusive LEDC servo adapter; startup reserves channels with zero duty. */
#ifndef HAND_PWM_H
#define HAND_PWM_H
#include <stdbool.h>
#include <stdint.h>
/**
 * @brief Pre-configures the 50 Hz/14-bit LEDC timer and all five servo channels idle LOW.
 * @return True on success; false on any SDK failure.
 * @note Call once at startup so subsequent hand_pwm_apply() calls do not allocate.
 */
bool hand_pwm_init(void);
/**
 * @brief Applies a servo reference or suppresses pulses for one channel.
 * @param[in] index Zero-based finger 0..4, mapped only to carrier servo pads.
 * @param[in] position_deg Finite open-loop reference 0..180 degrees.
 * @param[in] relaxed True stops an attached LEDC channel at idle LOW; false
 * applies 500..2500 microsecond pulses using preconfigured 50 Hz/14-bit PWM.
 * @return True on success; false for invalid arguments or any SDK failure.
 * @pre hand_pwm_init() succeeded before the loop.
 * @note Single-task owner. No channel/timer creation occurs in this API.
 * A write failure attempts idle LOW and remains an error.
 * Holding is requested with relaxed=false even when controller enabled=false.
 */
bool hand_pwm_apply(uint32_t index, float position_deg, bool relaxed);
#endif /* HAND_PWM_H */
