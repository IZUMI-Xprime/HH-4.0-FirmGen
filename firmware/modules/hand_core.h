/* Portable hand safety state; caller owns sampling, time and output application. */
#ifndef HAND_CORE_H
#define HAND_CORE_H
#include <stdbool.h>
#include <stdint.h>
#include "hand_motion.h"
#define HAND_FINGERS (5U)
#define HAND_ESTOP_REASON_BYTES (48U)

typedef enum { HAND_SAFE, HAND_MANUAL, HAND_CAMERA, HAND_GESTURE, HAND_TWIN, HAND_CALIBRATION } hand_mode_t;
typedef enum { HAND_GRIP_GENTLE, HAND_GRIP_NORMAL, HAND_GRIP_FIRM } hand_grip_t;
typedef enum { HAND_OK, HAND_INVALID, HAND_NOT_READY, HAND_DISABLED, HAND_FAULT, HAND_LIMIT, HAND_WRONG_MODE } hand_result_t;
typedef enum { HAND_LED_OFF, HAND_LED_SOLID, HAND_LED_RAINBOW, HAND_LED_CHASE, HAND_LED_PULSE, HAND_LED_STATUS } hand_led_pattern_t;
typedef struct
{
    bool enabled;
    hand_led_pattern_t pattern;
    uint8_t r, g, b, brightness;
} hand_led_ring_t;

/* Grip profiles scale only speed and protection thresholds; base limits stay authoritative. */
static inline float hand_grip_speed_scale(hand_grip_t grip)
{
    return grip == HAND_GRIP_GENTLE ? 0.50F : (grip == HAND_GRIP_FIRM ? 1.0F : 0.80F);
}

static inline float hand_grip_current_scale(hand_grip_t grip)
{
    return grip == HAND_GRIP_GENTLE ? 0.60F : (grip == HAND_GRIP_FIRM ? 0.95F : 0.80F);
}

typedef struct
{
    float open_deg, closed_deg, speed_deg_s, max_speed_deg_s;
    float accel_deg_s2, max_accel_deg_s2, jerk_deg_s3, max_jerk_deg_s3;
    float idle_a, contact_delta_a, warn_a, max_a;
} hand_defaults_t;

typedef struct
{
    bool input_low, candidate_low, input_valid, attached, selected, available;
    bool limit, fault, warning, contact, enabled, relaxed, moving;
    bool current_valid, has_sample, contact_pending, overcurrent_pending;
    int8_t limit_direction;
    uint32_t candidate_ms, contact_ms, overcurrent_ms, sample_ms;
    float commanded_deg, target_deg, current_a, baseline_a, peak_a, movement_a;
    hand_motion_t trajectory;
    hand_motion_profile_t profile;
    hand_grip_t grip;
    float open_deg, closed_deg, min_deg, max_deg, speed_deg_s, gesture_speed_deg_s, gesture_start_deg;
    float accel_deg_s2, jerk_deg_s3;
    bool open_calibrated, closed_calibrated, baseline_calibrated, force_calibrated;
    float force_n_per_a, force_offset_n;
    uint16_t raw_adc;
    float filtered_adc, shunt_voltage;
} hand_finger_t;

typedef struct
{
    hand_finger_t fingers[HAND_FINGERS];
    hand_mode_t mode;
    bool manual_selection, estop, camera_lost, scan_pending;
    bool status_requested, camera_stop;
    bool gesture_playing;
    char gesture_cancel_reason[24];
    char active_gesture[24];
    uint32_t gesture_start_ms;
    uint32_t camera_ms;
    char estop_reason[HAND_ESTOP_REASON_BYTES];
    hand_led_ring_t led_ring;
} hand_core_t;

/** @brief Immutable per-finger defaults in Thumb through Little order. */
extern const hand_defaults_t hand_defaults[HAND_FINGERS];

/**
 * @brief Resets RAM state to SAFE, relaxed, AUTO with unqualified inputs.
 * @param[out] hand Caller-owned state; NULL is ignored.
 * @param[in] now_ms Monotonic wrapping 32-bit milliseconds.
 * @note No hardware access. Call once before other APIs; single-owner task only.
 */
void hand_core_init(hand_core_t *hand, uint32_t now_ms);

/**
 * @brief Qualifies input levels and updates finger presence.
 * @param[in,out] hand Initialized single-owner state; NULL is ignored.
 * @param[in] low Borrowed five samples, true for electrical LOW; NULL is ignored.
 * @param[in] now_ms Wrapping milliseconds, calls separated by less than 2^31 ms.
 * @note Requires 20 ms unchanged samples. NO switch closed (LOW) means the finger
 * is inserted; open (HIGH) means it is released. Inputs never trip a motion limit.
 */
void hand_core_inputs(hand_core_t *hand, const bool low[HAND_FINGERS], uint32_t now_ms);

/**
 * @brief Applies a validated filtered-current sample to one finger's protection.
 * @param[in,out] hand Initialized state; NULL is ignored.
 * @param[in] index Zero-based finger index, 0..4.
 * @param[in] current_a Filtered amperes, finite and nonnegative.
 * @param[in] valid False latches a fault, disables and stops motion.
 * @param[in] now_ms Wrapping millisecond timestamp.
 * @note Contact qualifies at 60 ms; overcurrent at 120 ms. Faults remain latched.
 */
void hand_core_current(hand_core_t *hand, uint32_t index, float current_a, bool valid, uint32_t now_ms);

/**
 * @brief Validates and sets one available, enabled finger target.
 * @param[in,out] hand Initialized state.
 * @param[in] index Zero-based finger index, 0..4.
 * @param[in] target_deg Finite angle in 0..180 degrees.
 * @return HAND_OK on acceptance, HAND_INVALID on bad arguments, HAND_NOT_READY
 * on detached/invalid current, HAND_DISABLED if disabled, HAND_FAULT if latched,
 * HAND_WRONG_MODE in SAFE, HAND_LIMIT for prohibited limit direction.
 */
hand_result_t hand_core_target(hand_core_t *hand, uint32_t index, float target_deg);

/**
 * @brief Latches emergency stop with the default reason.
 * @param[in,out] hand Initialized state; NULL is ignored.
 */
void hand_core_estop(hand_core_t *hand);

/**
 * @brief Latches emergency stop with a caller-supplied reason and holds outputs.
 * @param[in,out] hand Initialized state; NULL is ignored.
 * @param[in] reason Borrowed reason text; NULL or empty keeps "emergency stop".
 * @note Caller must apply output state; does not itself write PWM.
 */
void hand_core_estop_reason(hand_core_t *hand, const char *reason);

/**
 * @brief Stops camera motion once accepted-command age exceeds 750 ms.
 * @param[in,out] hand Initialized state; NULL is ignored.
 * @param[in] now_ms Wrapping millisecond timestamp.
 * @note Caller updates camera_ms only after an accepted camera motion command.
 * Hold behavior leaves the pending trajectory running to its target; stop
 * behavior snaps all targets to the current commanded reference.
 */
void hand_core_camera_watchdog(hand_core_t *hand, uint32_t now_ms);

/**
 * @brief Advances enabled references and holds on invalid timing or protection state.
 * @param[in,out] hand Initialized single-owner state; NULL ignored.
 * @param[in] elapsed_ms Actual elapsed interval; 1..100 ms supported, otherwise holds.
 * @note Does not write hardware. Caller applies commanded_deg/relaxed afterward.
 */
void hand_core_step(hand_core_t *hand, uint32_t elapsed_ms);
#endif /* HAND_CORE_H */
