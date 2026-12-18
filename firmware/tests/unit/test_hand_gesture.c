/* Executes analytic gesture admission and endpoint behavior on the host. */
#include "hand_gesture.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
int main(void)
{
    assert(hand_gesture_feasible(90.0F, 91.0F, 70.0F, 220.0F, 1000.0F));
    assert(!hand_gesture_feasible(0.0F, 180.0F, 120.0F, 360.0F, 1800.0F));
    assert(!hand_gesture_feasible(90.0F, 91.0F, 1.0F, 220.0F, 1000.0F));
    assert(!hand_gesture_feasible(90.0F, 91.0F, 70.0F, 1.0F, 1000.0F));
    assert(!hand_gesture_feasible(90.0F, 91.0F, 70.0F, 220.0F, 1.0F));
    assert(!hand_gesture_feasible(NAN, 90.0F, 70.0F, 220.0F, 1000.0F));
    assert(hand_gesture_feasible(90.0F, 90.0F, 1.0F, 1.0F, 1.0F));
    assert(hand_gesture_position(90.0F, 91.0F, 0U) == 90.0F);
    assert(fabsf(hand_gesture_position(90.0F, 91.0F, 350U) - 90.5F) < 0.0001F);
    assert(hand_gesture_position(90.0F, 91.0F, 700U) == 91.0F);
    assert(hand_gesture_position(90.0F, 91.0F, 701U) == 91.0F);
    assert(hand_gesture_velocity(90.0F, 91.0F, 0U) == 0.0F);
    assert(hand_gesture_velocity(90.0F, 91.0F, 700U) == 0.0F);
    assert(fabsf(hand_gesture_velocity(90.0F, 91.0F, 350U) - 1.875F / 0.700F) < 0.0001F);
    assert(hand_gesture_velocity(91.0F, 90.0F, 350U) < 0.0F);
    float previous = 90.0F;
    for (unsigned ms = 1U; ms <= 700U; ++ms)
    {
        const float position = hand_gesture_position(90.0F, 91.0F, ms);
        assert(position >= previous && position <= 91.0F);
        previous = position;
    }
    puts("PASS gesture: admission velocity/acceleration/jerk, invalid inputs, zero move, endpoints, midpoint, monotonicity");
    return 0;
}
