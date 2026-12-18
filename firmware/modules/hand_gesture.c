/* Quintic s(u)=10u^3-15u^4+6u^5 has zero endpoint velocity/acceleration. */
#include "hand_gesture.h"
#include <math.h>
static const float DURATION_S = 0.700F;
bool hand_gesture_feasible(float from_deg, float to_deg, float speed_deg_s,
                           float accel_deg_s2, float jerk_deg_s3)
{
    if (!isfinite(from_deg) || !isfinite(to_deg) || !isfinite(speed_deg_s) ||
        !isfinite(accel_deg_s2) || !isfinite(jerk_deg_s3) ||
        (from_deg < 0.0F) || (from_deg > 180.0F) || (to_deg < 0.0F) || (to_deg > 180.0F) ||
        (speed_deg_s <= 0.0F) || (accel_deg_s2 <= 0.0F) || (jerk_deg_s3 <= 0.0F))
    {
        return false;
    }
    const float distance = fabsf(to_deg - from_deg);
    /* Exact maxima: s'=15/8, |s''|=10/sqrt(3), |s'''|=60. */
    return (distance * 1.875F / DURATION_S <= speed_deg_s) &&
           (distance * (10.0F / sqrtf(3.0F)) / (DURATION_S * DURATION_S) <= accel_deg_s2) &&
           (distance * 60.0F / (DURATION_S * DURATION_S * DURATION_S) <= jerk_deg_s3);
}
float hand_gesture_velocity(float from_deg, float to_deg, uint32_t elapsed_ms)
{
    if (elapsed_ms >= 700U)
    {
        return 0.0F;
    }
    const float u = (float)elapsed_ms / 700.0F;
    const float one_minus_u = 1.0F - u;
    return (to_deg - from_deg) / DURATION_S * 30.0F * u * u * one_minus_u * one_minus_u;
}

float hand_gesture_position(float from_deg, float to_deg, uint32_t elapsed_ms)
{
    if (elapsed_ms >= 700U)
    {
        return to_deg;
    }
    const float u = (float)elapsed_ms / 700.0F;
    const float fraction = u * u * u * (10.0F + u * (-15.0F + 6.0F * u));
    return from_deg + (to_deg - from_deg) * fraction;
}
