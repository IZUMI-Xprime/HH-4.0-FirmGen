/* Analytic 700 ms rest-to-rest quintic gesture evaluation and admission. */
#ifndef HAND_GESTURE_H
#define HAND_GESTURE_H
#include <stdbool.h>
#include <stdint.h>
/**
 * @brief Checks analytical peak derivatives of the 700 ms quintic path.
 * @param[in] from_deg Finite starting angle in 0..180 degrees.
 * @param[in] to_deg Finite target angle in 0..180 degrees.
 * @param[in] speed_deg_s Positive finite velocity limit.
 * @param[in] accel_deg_s2 Positive finite acceleration limit.
 * @param[in] jerk_deg_s3 Positive finite jerk limit.
 * @return True iff all three peak derivatives fit the supplied limits.
 */
bool hand_gesture_feasible(float from_deg, float to_deg, float speed_deg_s,
                           float accel_deg_s2, float jerk_deg_s3);
/**
 * @brief Evaluates the quintic reference at elapsed time, clamped at 700 ms.
 * @param[in] from_deg Starting angle, validated by admission.
 * @param[in] to_deg Target angle, validated by admission.
 * @param[in] elapsed_ms Unsigned elapsed time since accepted start.
 * @return Interpolated degrees; exact endpoints at 0 and at/after 700 ms.
 */
float hand_gesture_position(float from_deg, float to_deg, uint32_t elapsed_ms);
/**
 * @brief Evaluates the analytic velocity of the admitted quintic gesture.
 * @param[in] from_deg Starting angle in degrees.
 * @param[in] to_deg Target angle in degrees.
 * @param[in] elapsed_ms Elapsed milliseconds; at/after 700 returns zero.
 * @return Velocity in degrees/second; zero at both endpoints.
 */
float hand_gesture_velocity(float from_deg, float to_deg, uint32_t elapsed_ms);
#endif /* HAND_GESTURE_H */
