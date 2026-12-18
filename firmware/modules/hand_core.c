/* Portable carrier presence, directional limits and per-finger current protection. */
#include "hand_core.h"
#include <stdio.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

static const uint32_t INPUT_DEBOUNCE_MS = 20U;
static const uint32_t CONTACT_HOLD_MS = 60U;
static const uint32_t OVERCURRENT_HOLD_MS = 120U;
static const uint32_t CAMERA_TIMEOUT_MS = 750U;
static const float CONTACT_RELEASE_RATIO = 0.65F;
static const float BASELINE_ADAPT_ALPHA = 0.001F;
static const float MOVEMENT_AVERAGE_ALPHA = 0.05F;

const hand_defaults_t hand_defaults[HAND_FINGERS] = {
    {150,35,70,120,220,360,1000,1800,0.060F,0.040F,0.50F,0.70F},
    {160,25,80,140,260,420,1200,2200,0.060F,0.035F,0.50F,0.70F},
    {160,20,80,140,260,420,1200,2200,0.060F,0.035F,0.50F,0.70F},
    {155,30,75,130,240,400,1100,2000,0.055F,0.035F,0.45F,0.65F},
    {150,35,70,120,220,380,1000,1900,0.050F,0.030F,0.40F,0.60F}
};

/* Hold the planner reference without changing attachment or fault ownership. */
static void hand_core_hold(hand_finger_t *finger)
{
    finger->moving = false;
    finger->target_deg = finger->commanded_deg;
    finger->trajectory.position_deg = finger->commanded_deg;
    finger->trajectory.target_deg = finger->commanded_deg;
    finger->trajectory.velocity_deg_s = 0.0F;
    finger->trajectory.acceleration_deg_s2 = 0.0F;
    finger->trajectory.moving = false;
    finger->gesture_speed_deg_s = 0.0F;
}

void hand_core_init(hand_core_t *hand, uint32_t now_ms)
{
    if (hand == NULL)
    {
        return;
    }
    memset(hand, 0, sizeof(*hand));
    hand->mode = HAND_SAFE;
    hand->scan_pending = true;
    hand->camera_ms = now_ms;
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        finger->relaxed = true;
        finger->selected = true;
        finger->commanded_deg = hand_defaults[index].open_deg;
        finger->target_deg = finger->commanded_deg;
        finger->trajectory.position_deg = finger->commanded_deg;
        finger->trajectory.target_deg = finger->commanded_deg;
        finger->profile = HAND_TRAPEZOID;
        finger->grip = HAND_GRIP_NORMAL;
        finger->open_deg = hand_defaults[index].open_deg;
        finger->closed_deg = hand_defaults[index].closed_deg;
        finger->min_deg = 0.0F;
        finger->max_deg = 180.0F;
        finger->speed_deg_s = hand_defaults[index].speed_deg_s;
        finger->accel_deg_s2 = hand_defaults[index].accel_deg_s2;
        finger->jerk_deg_s3 = hand_defaults[index].jerk_deg_s3;
        finger->baseline_a = hand_defaults[index].idle_a;
        finger->movement_a = hand_defaults[index].idle_a;
        finger->candidate_ms = now_ms;
    }
}

void hand_core_inputs(hand_core_t *hand, const bool low[HAND_FINGERS], uint32_t now_ms)
{
    if ((hand == NULL) || (low == NULL))
    {
        return;
    }
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        if (low[index] != finger->candidate_low)
        {
            finger->candidate_low = low[index];
            finger->candidate_ms = now_ms;
        }
        if ((uint32_t)(now_ms - finger->candidate_ms) < INPUT_DEBOUNCE_MS)
        {
            continue;
        }
        const bool first = !finger->input_valid;
        const bool falling = !finger->input_low && low[index];
        finger->input_low = low[index];
        finger->input_valid = true;
        if (first)
        {
            finger->attached = low[index];
            finger->left_home = !low[index];
        }
        else if (!hand->manual_selection && !finger->attached && falling)
        {
            finger->attached = true;
            finger->left_home = false;
        }
        finger->available = hand->manual_selection ? finger->selected : finger->attached;
        if (!low[index])
        {
            finger->left_home = true;
            finger->limit = false;
            finger->limit_direction = 0;
        }
        else if (!first && falling && finger->available && finger->left_home)
        {
            /* A reversal can still have velocity toward the previous target. */
            const float velocity = finger->trajectory.velocity_deg_s;
            finger->limit_direction = velocity > 0.0F ? 1 : (velocity < 0.0F ? -1 : 0);
            finger->limit = true;
            if (hand->gesture_playing)
            {
                memcpy(hand->gesture_cancel_reason, "limit", 6U);
                hand->gesture_playing = false;
                hand->active_gesture[0] = '\0';
                for (uint32_t other = 0U; other < HAND_FINGERS; ++other)
                {
                    hand_core_hold(&hand->fingers[other]);
                }
            }
            hand_core_hold(finger);
        }
        if (!finger->available)
        {
            hand_core_hold(finger);
            finger->enabled = false;
            finger->relaxed = true;
        }
    }
}

void hand_core_current(hand_core_t *hand, uint32_t index, float current_a, bool valid, uint32_t now_ms)
{
    if ((hand == NULL) || (index >= HAND_FINGERS))
    {
        return;
    }
    hand_finger_t *finger = &hand->fingers[index];
    finger->current_valid = valid && isfinite(current_a) && (current_a >= 0.0F);
    if (!finger->current_valid)
    {
        finger->fault = true;
        finger->enabled = false;
        hand_core_hold(finger);
        return;
    }
    finger->current_a = current_a;
    if (current_a > finger->peak_a)
    {
        finger->peak_a = current_a;
    }
    const hand_defaults_t *defaults = &hand_defaults[index];
    const float current_scale = hand_grip_current_scale(finger->grip);
    const float deviation_a = fmaxf(0.0F, current_a - finger->baseline_a);
    if (deviation_a > defaults->contact_delta_a)
    {
        if (!finger->contact_pending)
        {
            finger->contact_pending = true;
            finger->contact_ms = now_ms;
        }
        if ((uint32_t)(now_ms - finger->contact_ms) >= CONTACT_HOLD_MS)
        {
            finger->contact = true;
        }
    }
    else
    {
        finger->contact_pending = false;
        if (deviation_a <= defaults->contact_delta_a * CONTACT_RELEASE_RATIO)
        {
            finger->contact = false;
        }
    }
    finger->warning = current_a >= defaults->warn_a * current_scale;
    if (!finger->moving && !finger->contact && !finger->fault &&
        !finger->contact_pending && !finger->warning)
    {
        /* Slow 10-second-scale adaptation at 100 Hz avoids absorbing contact steps. */
        finger->baseline_a += BASELINE_ADAPT_ALPHA * (current_a - finger->baseline_a);
    }
    else if (finger->moving && !finger->contact && !finger->fault)
    {
        finger->movement_a += MOVEMENT_AVERAGE_ALPHA * (current_a - finger->movement_a);
    }
    if (current_a >= defaults->max_a * current_scale)
    {
        if (!finger->overcurrent_pending)
        {
            finger->overcurrent_pending = true;
            finger->overcurrent_ms = now_ms;
        }
        if ((uint32_t)(now_ms - finger->overcurrent_ms) >= OVERCURRENT_HOLD_MS)
        {
            finger->fault = true;
            finger->enabled = false;
            hand_core_hold(finger);
        }
    }
    else
    {
        finger->overcurrent_pending = false;
    }
}

hand_result_t hand_core_target(hand_core_t *hand, uint32_t index, float target_deg)
{
    if ((hand == NULL) || (index >= HAND_FINGERS) || !isfinite(target_deg) ||
        (target_deg < 0.0F) || (target_deg > 180.0F))
    {
        return HAND_INVALID;
    }
    hand_finger_t *finger = &hand->fingers[index];
    if ((target_deg < finger->min_deg) || (target_deg > finger->max_deg))
    {
        return HAND_INVALID;
    }
    if (hand->estop || finger->fault)
    {
        return HAND_FAULT;
    }
    if (hand->mode == HAND_SAFE)
    {
        return HAND_WRONG_MODE;
    }
    if (!finger->available || !finger->current_valid)
    {
        return HAND_NOT_READY;
    }
    if (!finger->enabled || finger->relaxed)
    {
        return HAND_DISABLED;
    }
    const float delta_deg = target_deg - finger->commanded_deg;
    if (finger->limit && (delta_deg != 0.0F) &&
        ((finger->limit_direction == 0) ||
         ((delta_deg > 0.0F) && (finger->limit_direction > 0)) ||
         ((delta_deg < 0.0F) && (finger->limit_direction < 0))))
    {
        return HAND_LIMIT;
    }
    if (finger->limit)
    {
        /* A permitted retreat must not inherit velocity pointing into the stop. */
        finger->trajectory.velocity_deg_s = 0.0F;
        finger->trajectory.acceleration_deg_s2 = 0.0F;
    }
    finger->target_deg = target_deg;
    finger->trajectory.target_deg = target_deg;
    finger->moving = delta_deg != 0.0F;
    return HAND_OK;
}

void hand_core_step(hand_core_t *hand, uint32_t elapsed_ms)
{
    if (hand == NULL)
    {
        return;
    }
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        if (!finger->available || finger->relaxed || !finger->enabled || finger->fault ||
            hand->estop || (hand->mode == HAND_SAFE) || (elapsed_ms == 0U) || (elapsed_ms > 100U))
        {
            hand_core_hold(finger);
            continue;
        }
        if (!finger->moving)
        {
            hand_core_hold(finger);
            continue;
        }
        finger->trajectory.target_deg = finger->target_deg;
        const float active_speed = finger->speed_deg_s * hand_grip_speed_scale(finger->grip);
        const bool valid = hand_motion_step(&finger->trajectory, finger->profile, elapsed_ms,
            active_speed, finger->accel_deg_s2, finger->jerk_deg_s3);
        if (!valid)
        {
            finger->fault = true;
            finger->enabled = false;
            hand_core_hold(finger);
            continue;
        }
        if ((finger->trajectory.position_deg < finger->min_deg) ||
            (finger->trajectory.position_deg > finger->max_deg))
        {
            finger->fault = true;
            finger->enabled = false;
            hand_core_hold(finger);
            continue;
        }
        finger->commanded_deg = finger->trajectory.position_deg;
        finger->moving = finger->trajectory.moving;
        if (!finger->moving)
        {
            finger->gesture_speed_deg_s = 0.0F;
        }
    }
}

void hand_core_estop_reason(hand_core_t *hand, const char *reason)
{
    if (hand == NULL)
    {
        return;
    }
    if (hand->gesture_playing)
    {
        memcpy(hand->gesture_cancel_reason, "estop", 6U);
    }
    hand->estop = true;
    hand->camera_lost = false;
    hand->gesture_playing = false;
    hand->active_gesture[0] = '\0';
    hand->mode = HAND_SAFE;
    const char *text = (reason != NULL && reason[0] != '\0') ? reason : "emergency stop";
    (void)snprintf(hand->estop_reason, sizeof(hand->estop_reason), "%s", text);
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_core_hold(&hand->fingers[index]);
        hand->fingers[index].enabled = false;
    }
}

void hand_core_estop(hand_core_t *hand)
{
    hand_core_estop_reason(hand, "emergency stop");
}

void hand_core_camera_watchdog(hand_core_t *hand, uint32_t now_ms)
{
    if ((hand == NULL) || (hand->mode != HAND_CAMERA) || hand->camera_lost)
    {
        return;
    }
    if ((uint32_t)(now_ms - hand->camera_ms) > CAMERA_TIMEOUT_MS)
    {
        hand->camera_lost = true;
        if (hand->camera_stop)
        {
            /* STOP behavior halts trajectories immediately; hold keeps the target. */
            for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
            {
                hand_core_hold(&hand->fingers[index]);
            }
        }
    }
}
