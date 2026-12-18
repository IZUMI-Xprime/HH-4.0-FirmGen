/* Host behavioral regression cases using actual portable hand state logic. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "hand_core.h"

int main(void)
{
    hand_core_t hand;
    hand_core_init(&hand, UINT32_MAX - 10U);
    assert(hand.mode == HAND_SAFE && !hand.estop);
    const bool low[5] = {true, true, true, true, true};
    hand_core_inputs(&hand, low, UINT32_MAX - 10U);
    hand_core_inputs(&hand, low, 8U);
    assert(!hand.fingers[0].input_valid);
    hand_core_inputs(&hand, low, 9U);
    assert(hand.fingers[0].input_valid && hand.fingers[0].available);
    assert(hand_core_target(&hand, 0U, 150.0F) == HAND_WRONG_MODE);
    hand.mode = HAND_MANUAL;
    hand_core_current(&hand, 0U, 0.0F, true, 10U);
    assert(hand_core_target(&hand, 0U, 150.0F) == HAND_DISABLED);
    hand.fingers[0].enabled = true;
    hand.fingers[0].relaxed = true;
    assert(hand_core_target(&hand, 0U, 150.0F) == HAND_DISABLED);
    hand.fingers[0].relaxed = false;
    assert(hand_core_target(&hand, 0U, 150.0F) == HAND_OK);
    assert(hand_core_target(&hand, 0U, 181.0F) == HAND_INVALID);
    hand_core_current(&hand, 0U, 1.0F, true, 20U);
    hand_core_current(&hand, 0U, 1.0F, true, 139U);
    assert(!hand.fingers[0].fault);
    hand_core_current(&hand, 0U, 1.0F, true, 140U);
    assert(hand.fingers[0].fault && !hand.fingers[0].enabled);
    assert(!hand.fingers[1].fault);
    hand_core_estop(&hand);
    assert(hand.estop && hand.mode == HAND_SAFE);
    hand_core_init(&hand, UINT32_MAX - 500U);
    hand.mode = HAND_CAMERA;
    hand_core_camera_watchdog(&hand, 249U);
    assert(!hand.camera_lost);
    hand_core_camera_watchdog(&hand, 250U);
    assert(hand.camera_lost);
    /* Hold behavior leaves the pending target untouched for trajectory completion. */
    hand_core_init(&hand, 0U);
    hand.mode = HAND_CAMERA;
    hand.fingers[0].available = true;
    hand.fingers[0].enabled = true;
    hand.fingers[0].relaxed = false;
    hand.fingers[0].commanded_deg = 180.0F;
    hand.fingers[0].target_deg = 150.0F;
    hand.fingers[0].moving = true;
    hand.camera_stop = false;
    hand_core_camera_watchdog(&hand, 751U);
    assert(hand.camera_lost && hand.fingers[0].moving && hand.fingers[0].target_deg == 150.0F);
    /* Stop behavior snaps every target to the current reference but keeps enable. */
    hand_core_init(&hand, 0U);
    hand.mode = HAND_CAMERA;
    hand.fingers[0].available = true;
    hand.fingers[0].enabled = true;
    hand.fingers[0].relaxed = false;
    hand.fingers[0].commanded_deg = 180.0F;
    hand.fingers[0].target_deg = 150.0F;
    hand.fingers[0].moving = true;
    hand.camera_stop = true;
    hand_core_camera_watchdog(&hand, 751U);
    assert(hand.camera_lost && !hand.fingers[0].moving && hand.fingers[0].target_deg == 180.0F);
    assert(hand.fingers[0].enabled && !hand.fingers[0].relaxed);
    /* Limit switches are NO presence checks: closed=LOW attached, open=HIGH detached. */
    hand_core_init(&hand, 0U);
    hand.mode = HAND_MANUAL;
    const bool open[5] = {false, false, false, false, false};
    hand_core_inputs(&hand, open, 0U);
    hand_core_inputs(&hand, open, 20U);
    assert(hand.fingers[0].input_valid && !hand.fingers[0].attached && !hand.fingers[0].available);
    assert(!hand.fingers[0].limit && hand.fingers[0].limit_direction == 0);
    const bool closed[5] = {true, false, false, false, false};
    hand_core_inputs(&hand, closed, 21U);
    hand_core_inputs(&hand, closed, 41U);
    assert(hand.fingers[0].attached && hand.fingers[0].available);
    assert(!hand.fingers[0].limit && hand.fingers[0].limit_direction == 0);
    hand_core_current(&hand, 0U, 0.0F, true, 42U);
    hand.fingers[0].enabled = true;
    hand.fingers[0].relaxed = false;
    assert(hand_core_target(&hand, 0U, 150.0F) == HAND_OK);
    assert(!hand.fingers[0].limit);
    hand_core_inputs(&hand, open, 43U);
    hand_core_inputs(&hand, open, 63U);
    assert(!hand.fingers[0].attached && !hand.fingers[0].available);
    assert(!hand.fingers[0].enabled && hand.fingers[0].relaxed);
    assert(!hand.fingers[0].limit && hand.fingers[0].limit_direction == 0);
    hand_core_init(&hand, 0U);
    const bool inserted[5] = {true,false,false,false,false};
    const bool released[5] = {false,false,false,false,false};
    hand_core_inputs(&hand, inserted, 0U);
    hand_core_inputs(&hand, inserted, 20U);
    assert(hand.fingers[0].attached && !hand.fingers[0].limit);
    hand.fingers[0].enabled = true; hand.fingers[0].relaxed = false;
    hand_core_inputs(&hand, released, 30U);
    hand_core_inputs(&hand, released, 50U);
    assert(!hand.fingers[0].attached && !hand.fingers[0].available);
    assert(!hand.fingers[0].enabled && hand.fingers[0].relaxed && !hand.fingers[0].limit);
    hand_core_inputs(&hand, inserted, 60U);
    hand_core_inputs(&hand, inserted, 80U);
    assert(hand.fingers[0].attached && !hand.fingers[0].limit && !hand.fingers[0].enabled);
    puts("PASS core: SAFE, debounce wrap/boundary, target validation, fault 119/120ms, isolation, ESTOP, camera hold/stop 750/751ms, presence-only limit inputs");
    return 0;
}
