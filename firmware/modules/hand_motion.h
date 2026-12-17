/* Portable bounded-rate servo reference generator, independent of physical feedback. */
#ifndef HAND_MOTION_H
#define HAND_MOTION_H
#include <stdbool.h>
#include <stdint.h>
typedef enum { HAND_LINEAR, HAND_TRAPEZOID, HAND_SCURVE } hand_motion_profile_t;
typedef struct
{
    float position_deg, target_deg, velocity_deg_s, acceleration_deg_s2;
    bool moving;
} hand_motion_t;
/**
 * @brief Advances an open-loop reference by one explicit time interval.
 * @param[in,out] motion Finite state in degrees, degrees/s and degrees/s squared.
 * @param[in] profile Linear, trapezoid or jerk-limited scurve rate selection.
 * @param[in] elapsed_ms Interval 1..100 ms; larger gaps must be handled as a stop.
 * @param[in] speed_deg_s Positive finite velocity limit.
 * @param[in] accel_deg_s2 Positive finite acceleration limit.
 * @param[in] jerk_deg_s3 Positive finite jerk limit.
 * @return True when arguments are valid; false leaves state unchanged.
 * @note Target and position must be 0..180 degrees. Target crossing clamps the
 * reference to the target and clears velocity/acceleration. No position feedback.
 * The discrete scurve may reset derivatives on final arrival; bench tuning owed.
 */
bool hand_motion_step(hand_motion_t *motion, hand_motion_profile_t profile,
                      uint32_t elapsed_ms, float speed_deg_s, float accel_deg_s2, float jerk_deg_s3);
#endif /* HAND_MOTION_H */
