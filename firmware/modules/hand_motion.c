/* Discrete velocity/acceleration/jerk-bounded open-loop reference stepping. */
#include "hand_motion.h"
#include <math.h>
#include <stddef.h>

/* Saturation avoids overshooting the requested derivative increment. */
static float hand_motion_approach(float current, float target, float increment)
{
    return current + fmaxf(-increment, fminf(increment, target - current));
}

bool hand_motion_step(hand_motion_t *motion, hand_motion_profile_t profile,
                      uint32_t elapsed_ms, float speed_deg_s, float accel_deg_s2, float jerk_deg_s3)
{
    if ((motion == NULL) || (elapsed_ms == 0U) || (elapsed_ms > 100U) ||
        (profile < HAND_LINEAR) || (profile > HAND_SCURVE) ||
        !isfinite(speed_deg_s) || !isfinite(accel_deg_s2) || !isfinite(jerk_deg_s3) ||
        (speed_deg_s <= 0.0F) || (accel_deg_s2 <= 0.0F) || (jerk_deg_s3 <= 0.0F) ||
        !isfinite(motion->position_deg) || !isfinite(motion->target_deg) ||
        !isfinite(motion->velocity_deg_s) || !isfinite(motion->acceleration_deg_s2) ||
        (motion->position_deg < 0.0F) || (motion->position_deg > 180.0F) ||
        (motion->target_deg < 0.0F) || (motion->target_deg > 180.0F))
    {
        return false;
    }
    const float dt_s = (float)elapsed_ms / 1000.0F;
    const float remaining_deg = motion->target_deg - motion->position_deg;
    const float direction = remaining_deg >= 0.0F ? 1.0F : -1.0F;
    float desired_velocity = direction * speed_deg_s;
    if (profile != HAND_LINEAR)
    {
        const float stopping_speed = sqrtf(2.0F * accel_deg_s2 * fabsf(remaining_deg));
        desired_velocity = direction * fminf(speed_deg_s, stopping_speed);
    }
    if (profile == HAND_LINEAR)
    {
        motion->velocity_deg_s = desired_velocity;
        motion->acceleration_deg_s2 = 0.0F;
    }
    else if (profile == HAND_TRAPEZOID)
    {
        const float previous_velocity = motion->velocity_deg_s;
        motion->velocity_deg_s = hand_motion_approach(previous_velocity, desired_velocity, accel_deg_s2 * dt_s);
        motion->acceleration_deg_s2 = (motion->velocity_deg_s - previous_velocity) / dt_s;
    }
    else
    {
        const float desired_acceleration = fmaxf(-accel_deg_s2,
            fminf(accel_deg_s2, (desired_velocity - motion->velocity_deg_s) / dt_s));
        motion->acceleration_deg_s2 = hand_motion_approach(motion->acceleration_deg_s2,
            desired_acceleration, jerk_deg_s3 * dt_s);
        motion->velocity_deg_s = fmaxf(-speed_deg_s,
            fminf(speed_deg_s, motion->velocity_deg_s + motion->acceleration_deg_s2 * dt_s));
    }
    const float step_deg = motion->velocity_deg_s * dt_s;
    if ((remaining_deg == 0.0F) ||
        (((step_deg >= 0.0F) == (remaining_deg >= 0.0F)) && (fabsf(step_deg) >= fabsf(remaining_deg))))
    {
        motion->position_deg = motion->target_deg;
        motion->velocity_deg_s = 0.0F;
        motion->acceleration_deg_s2 = 0.0F;
        motion->moving = false;
    }
    else
    {
        motion->position_deg = fmaxf(0.0F, fminf(180.0F, motion->position_deg + step_deg));
        motion->moving = true;
    }
    return true;
}
