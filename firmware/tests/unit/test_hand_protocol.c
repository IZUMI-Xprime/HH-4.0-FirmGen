/* Host checks execute actual dispatch and static event queue with no hardware. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "hand_protocol.h"
static char output[8192];

static size_t send(const char *line, uint32_t now_ms)
{
    output[0] = '\0';
    return hand_protocol_reply(line, output, sizeof(output), now_ms);
}

static int has(const char *needle)
{
    return strstr(output, needle) != NULL;
}

static void ready_hand(hand_core_t *hand, hand_mode_t mode)
{
    hand_core_init(hand, 0U);
    hand_protocol_bind(hand);
    hand->mode = mode;
    hand->manual_selection = true;
    for (unsigned index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        finger->selected = true;
        finger->available = true;
        finger->input_valid = true;
        finger->attached = true;
        finger->input_low = false;
        finger->current_valid = true;
        finger->current_a = 0.02F;
        finger->has_sample = true;
        finger->enabled = true;
        finger->relaxed = false;
    }
}

int main(void)
{
    hand_core_t hand;
    ready_hand(&hand, HAND_MANUAL);
    assert(hand_protocol_reply("{\"command\":\"PING\",\"id\":9007199254740993}", output, sizeof(output), 0U) > 0U);
    assert(strstr(output, "9007199254740993") != NULL);
    assert(send("{\"command\":\"HELLO\",\"id\":1}", 0U) > 0U);
    assert(has("\"controller_ready\":true") && has("\"fingers\":5") && has("\"ok\":true"));
    assert(send("{\"command\":\"GET_CONFIG\",\"id\":2}", 0U) > 0U);
    assert(has("\"finger_count\":5") && has("\"attached_fingers\":5") && has("\"servo_gpio\":[9,15,16,0,7]"));
    assert(has("\"input_gpio\":[14,18,17,6,8]"));
    assert(has("\"finger_select_mode\":\"manual\"") && has("\"max_speed\":140.000"));
    assert(hand_protocol_telemetry(output, sizeof(output), 50U) > 0U);
    assert(has("\"controller_ready\":true") && has("\"attached_fingers\":5") && has("\"configured_fingers\":5"));
    assert(has("\"mode\":\"MANUAL\"") && has("\"fault_code\":\"NONE\"") && has("\"calibration_status\":\"uncalibrated\""));
    assert(has("\"grip_profile\":\"normal\"") && has("\"motion_profile\":\"trapezoid\"") && has("\"estimated_force_n\":null"));
    assert(has("\"inputs\":[false,false,false,false,false]"));

    /* Speed and profile configuration. */
    assert(send("{\"command\":\"SET_SPEED\",\"finger\":2,\"speed\":100,\"source\":\"manual\",\"id\":3}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.fingers[1].speed_deg_s > 99.9F && hand.fingers[1].speed_deg_s < 100.1F);
    assert(send("{\"command\":\"SET_SPEED\",\"finger\":2,\"speed\":50,\"accel\":300,\"jerk\":1500,\"id\":4}", 0U) > 0U);
    assert(hand.fingers[1].accel_deg_s2 > 299.0F && hand.fingers[1].jerk_deg_s3 > 1499.0F);
    assert(send("{\"command\":\"SET_SPEED\",\"finger\":2,\"speed\":50,\"accel\":300,\"id\":5}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT"));
    assert(send("{\"command\":\"SET_SPEED\",\"finger\":2,\"speed\":999,\"id\":6}", 0U) > 0U);
    assert(has("OUT_OF_RANGE"));
    assert(send("{\"command\":\"SET_PROFILE\",\"finger\":1,\"profile\":\"scurve\",\"id\":7}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.fingers[0].profile == HAND_SCURVE);
    assert(send("{\"command\":\"SET_PROFILE\",\"profile\":\"linear\",\"fingers\":[1,3],\"id\":8}", 0U) > 0U);
    assert(hand.fingers[0].profile == HAND_LINEAR && hand.fingers[2].profile == HAND_LINEAR);
    assert(hand.fingers[1].profile == HAND_TRAPEZOID);
    assert(send("{\"command\":\"SET_PROFILE\",\"finger\":1,\"profile\":\"bogus\",\"id\":9}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT"));
    assert(send("{\"command\":\"SET_GRIP_PROFILE\",\"finger\":1,\"profile\":\"gentle\",\"source\":\"manual\",\"id\":10}", 0U) > 0U);
    assert(hand.fingers[0].grip == HAND_GRIP_GENTLE && hand.fingers[1].grip == HAND_GRIP_NORMAL);
    assert(hand_protocol_telemetry(output, sizeof(output), 60U) > 0U);
    assert(has("\"grip_profile\":\"gentle\"") && has("\"max_current\":0.420000") && has("\"speed_limit\":35.000"));
    assert(send("{\"command\":\"SET_GRIP_PROFILE\",\"finger\":0,\"profile\":\"firm\",\"id\":11}", 0U) > 0U);
    assert(hand.fingers[0].grip == HAND_GRIP_FIRM && hand.fingers[4].grip == HAND_GRIP_FIRM);

    /* Motion commands and JOG clamping. */
    assert(send("{\"command\":\"SET_POSITION\",\"finger\":2,\"position\":160,\"id\":12}", 0U) > 0U);
    assert(has("\"ok\":true") && has("\"value\":160.0000") && hand.fingers[1].target_deg > 159.9F);
    assert(send("{\"command\":\"SET_POSITION\",\"finger\":2,\"position\":190,\"id\":13}", 0U) > 0U);
    assert(has("OUT_OF_RANGE"));
    assert(send("{\"command\":\"JOG\",\"finger\":2,\"delta\":50,\"id\":14}", 0U) > 0U);
    assert(has("\"value\":180.0000") && hand.fingers[1].target_deg > 179.9F);
    assert(send("{\"command\":\"JOG\",\"finger\":2,\"delta\":180,\"id\":15}", 0U) > 0U);
    assert(has("\"value\":180.0000"));
    assert(send("{\"command\":\"JOG\",\"finger\":2,\"delta\":181,\"id\":16}", 0U) > 0U);
    assert(has("OUT_OF_RANGE"));
    hand.fingers[4].enabled = false;
    assert(send("{\"command\":\"SET_POSITIONS\",\"positions\":[140,150,160,170,180],\"id\":17}", 0U) > 0U);
    assert(has("\"value\":4") && hand.fingers[0].target_deg < 140.1F && hand.fingers[4].target_deg > 179.9F);
    assert(send("{\"command\":\"SET_POSITIONS\",\"positions\":[140,150,160,170,190],\"id\":18}", 0U) > 0U);
    assert(has("OUT_OF_RANGE"));
    hand.fingers[4].enabled = true;
    assert(send("{\"command\":\"OPEN\",\"finger\":2,\"id\":19}", 0U) > 0U);
    assert(has("\"value\":1") && hand.fingers[1].target_deg > 179.9F);
    assert(send("{\"command\":\"CLOSE\",\"finger\":2,\"id\":20}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.fingers[1].target_deg < 140.1F);
    assert(send("{\"command\":\"OPEN\",\"finger\":6,\"id\":21}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT"));

    /* Scopes with finger 0, enable/disable/relax and faults. */
    hand_core_init(&hand, 0U);
    hand_protocol_bind(&hand);
    hand.mode = HAND_MANUAL;
    hand.manual_selection = true;
    for (unsigned index = 0U; index < HAND_FINGERS; ++index)
    {
        hand.fingers[index].selected = true;
        hand.fingers[index].available = true;
        hand.fingers[index].input_valid = true;
        hand.fingers[index].current_valid = true;
        hand.fingers[index].current_a = 0.02F;
    }
    assert(send("{\"command\":\"ENABLE\",\"finger\":0,\"source\":\"manual\",\"id\":22}", 0U) > 0U);
    assert(has("\"value\":5") && hand.fingers[0].enabled && hand.fingers[4].enabled);
    assert(send("{\"command\":\"STOP\",\"finger\":0,\"id\":23}", 0U) > 0U);
    assert(has("\"ok\":true"));
    assert(send("{\"command\":\"DISABLE\",\"finger\":1,\"id\":24}", 0U) > 0U);
    assert(!hand.fingers[0].enabled && !hand.fingers[0].relaxed);
    assert(send("{\"command\":\"RELAX\",\"finger\":1,\"id\":25}", 0U) > 0U);
    assert(hand.fingers[0].relaxed);
    hand.fingers[0].available = true; hand.fingers[0].current_valid = true; hand.fingers[0].fault = true;
    hand.fingers[1].available = true; hand.fingers[1].fault = true;
    assert(send("{\"command\":\"RESET_FAULT\",\"finger\":1,\"id\":26}", 0U) > 0U);
    assert(!hand.fingers[0].fault && hand.fingers[1].fault);
    assert(send("{\"command\":\"SET_PROFILE\",\"profile\":\"linear\",\"fingers\":[2,2],\"id\":27}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT") && hand.fingers[1].profile == HAND_TRAPEZOID);
    hand.fingers[0].fault = false;

    /* Finger selection mode and rescan. */
    assert(send("{\"command\":\"SET_FINGER_SELECTION\",\"fingers\":[true,false,true,false,true],\"id\":28}", 0U) > 0U);
    assert(hand.manual_selection && !hand.fingers[1].available && hand.fingers[2].available);
    assert(has("\"value\":3"));
    hand.fingers[0].input_low = true;
    hand.fingers[1].input_low = false;
    hand.fingers[2].input_low = true;
    hand.fingers[3].input_low = false;
    hand.fingers[4].input_low = true;
    assert(send("{\"command\":\"RESCAN_FINGERS\",\"id\":29}", 0U) > 0U);
    assert(!hand.manual_selection && hand.fingers[0].available && !hand.fingers[1].available && hand.fingers[2].available);
    assert(send("{\"command\":\"SET_FINGER_MODE\",\"mode\":\"manual\",\"id\":30}", 0U) > 0U);
    assert(hand.manual_selection && !hand.fingers[1].available);

    /* Presence switch: close attaches, open detaches, never a limit trip. */
    hand_core_init(&hand, 0U);
    hand_protocol_bind(&hand);
    const bool closed[5] = {true, false, false, false, false};
    const bool open[5] = {false, false, false, false, false};
    hand_core_inputs(&hand, closed, 0U);
    hand_core_inputs(&hand, closed, 20U);
    assert(hand.fingers[0].attached && hand.fingers[0].available && !hand.fingers[0].limit);
    hand_protocol_poll_events(21U);
    assert(hand_protocol_event(output, sizeof(output), 22U) > 0U);
    assert(strstr(output, "finger_presence") != NULL && strstr(output, "finger attached") != NULL);
    hand_core_inputs(&hand, open, 30U);
    hand_core_inputs(&hand, open, 50U);
    assert(!hand.fingers[0].attached && !hand.fingers[0].available && !hand.fingers[0].limit);
    hand_protocol_poll_events(51U);
    assert(hand_protocol_event(output, sizeof(output), 52U) > 0U);
    assert(strstr(output, "finger_presence") != NULL && strstr(output, "finger detached") != NULL);
    assert(hand_protocol_telemetry(output, sizeof(output), 53U) > 0U);
    assert(has("\"limit_triggered\":false") && has("\"limit_direction\":0"));

    /* Calibration actions use the shared protocol shape. */
    ready_hand(&hand, HAND_CALIBRATION);
    hand.fingers[0].commanded_deg = 180.0F;
    hand.fingers[0].trajectory.position_deg = 180.0F;
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_open\",\"id\":31}", 0U) > 0U);
    assert(has("\"value\":180.0000") && hand.fingers[0].open_calibrated && !hand.fingers[0].closed_calibrated);
    hand.fingers[0].commanded_deg = 140.0F;
    hand.fingers[0].trajectory.position_deg = 140.0F;
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_closed\",\"id\":32}", 0U) > 0U);
    assert(hand.fingers[0].closed_calibrated);
    assert(hand_protocol_telemetry(output, sizeof(output), 70U) > 0U);
    assert(has("\"calibrated\":true") && has("\"calibration_status\":\"calibrated\""));
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_limits\",\"min\":140,\"max\":180,\"id\":33}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.fingers[0].min_deg > 139.9F && hand.fingers[0].max_deg < 180.1F);
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_limits\",\"min\":160,\"max\":180,\"id\":34}", 0U) > 0U);
    assert(has("LIMIT_VIOLATION"));
    hand.fingers[0].moving = true;
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_current_baseline\",\"id\":35}", 0U) > 0U);
    assert(has("BUSY"));
    hand.fingers[0].moving = false;
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_current_baseline\",\"id\":36}", 0U) > 0U);
    assert(hand.fingers[0].baseline_calibrated);
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"set_force_calibration\",\"n_per_a\":2.5,\"offset_n\":0.1,\"id\":37}", 0U) > 0U);
    assert(hand.fingers[0].force_calibrated && hand.fingers[0].force_offset_n > 0.09F);
    assert(hand_protocol_telemetry(output, sizeof(output), 80U) > 0U);
    assert(has("\"estimated_force_n\":0.150000"));
    assert(send("{\"command\":\"CALIBRATE\",\"finger\":1,\"action\":\"clear_force_calibration\",\"id\":38}", 0U) > 0U);
    assert(!hand.fingers[0].force_calibrated);

    /* Pose library, gesture playback and cancellation events. */
    ready_hand(&hand, HAND_MANUAL);
    assert(send("{\"command\":\"SAVE_POSE\",\"name\":\"open_hand\",\"id\":39}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT"));
    hand.fingers[0].target_deg = 80.0F;
    assert(send("{\"command\":\"SAVE_POSE\",\"name\":\"custom_a\",\"id\":40}", 0U) > 0U);
    assert(has("\"ok\":true"));
    assert(send("{\"command\":\"LIST_GESTURES\",\"id\":41}", 0U) > 0U);
    assert(has("\"name\":\"custom_a\"") && has("\"keyframes\":1") && has("\"builtin\":true"));
    assert(send("{\"command\":\"DELETE_POSE\",\"name\":\"open_hand\",\"id\":42}", 0U) > 0U);
    assert(has("INVALID_ARGUMENT"));
    assert(send("{\"command\":\"DELETE_POSE\",\"name\":\"custom_a\",\"id\":43}", 0U) > 0U);
    assert(has("\"ok\":true"));
    assert(send("{\"command\":\"DELETE_POSE\",\"name\":\"custom_a\",\"id\":44}", 0U) > 0U);
    assert(has("NOT_FOUND"));
    ready_hand(&hand, HAND_GESTURE);
    assert(send("{\"command\":\"PLAY_GESTURE\",\"name\":\"pointing\",\"source\":\"gesture\",\"id\":45}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.gesture_playing && strcmp(hand.active_gesture, "pointing") == 0);
    assert(hand.fingers[0].target_deg < 140.1F && hand.fingers[1].target_deg > 179.9F);
    hand_protocol_poll_events(90U);
    bool started = false;
    while (hand_protocol_event(output, sizeof(output), 91U) > 0U)
    {
        started = started || has("gesture_started");
    }
    assert(started);
    assert(send("{\"command\":\"STOP\",\"source\":\"manual\",\"id\":46}", 0U) > 0U);
    assert(!hand.gesture_playing && has("\"ok\":true"));

    /* Camera keepalive on PING, camera mode gating and clear behaviour. */
    ready_hand(&hand, HAND_CAMERA);
    hand.camera_lost = true;
    assert(send("{\"command\":\"PING\",\"source\":\"camera\",\"id\":47}", 0U) > 0U);
    assert(has("\"mode\":\"CAMERA\"") && !hand.camera_lost && hand.camera_ms == 0U);
    assert(send("{\"command\":\"SET_POSITION\",\"finger\":1,\"position\":100,\"source\":\"manual\",\"id\":48}", 0U) > 0U);
    assert(has("WRONG_MODE"));
    assert(send("{\"command\":\"SET_POSITION\",\"finger\":1,\"position\":160,\"source\":\"camera\",\"id\":49}", 0U) > 0U);
    assert(has("\"ok\":true") && hand.camera_ms == 0U);

    /* E-stop reason, clear preconditions and BUSY/no-mutation admission. */
    assert(send("{\"command\":\"ESTOP\",\"reason\":\"test stop\",\"id\":50}", 0U) > 0U);
    assert(hand.estop && has("\"ok\":true"));
    assert(hand_protocol_telemetry(output, sizeof(output), 100U) > 0U);
    assert(has("\"estop\":true") && has("\"estop_reason\":\"test stop\""));
    hand.fingers[1].fault = true;
    assert(send("{\"command\":\"CLEAR_ESTOP\",\"source\":\"manual\",\"id\":51}", 0U) > 0U);
    assert(has("FAULT_ACTIVE") && hand.estop);
    hand.fingers[1].fault = false;
    assert(send("{\"command\":\"CLEAR_ESTOP\",\"source\":\"manual\",\"id\":52}", 0U) > 0U);
    assert(!hand.estop && has("\"ok\":true"));
    assert(hand_protocol_reply_admitted("{\"command\":\"SET_MODE\",\"mode\":\"MANUAL\",\"id\":53}", output, sizeof(output), 0U, false) > 0U);
    assert(strstr(output, "BUSY") != NULL && strstr(output, "53") != NULL);
    assert(hand.mode == HAND_SAFE);
    assert(hand_protocol_reply_admitted("{\"command\":\"ESTOP\",\"id\":54}", output, sizeof(output), 0U, false) > 0U);
    assert(hand.estop && strstr(output, "\"ok\":true") != NULL);
    hand.estop = false;
    hand.mode = HAND_CAMERA;
    hand.fingers[0].enabled = true;
    hand.fingers[0].relaxed = false;
    hand.fingers[0].moving = true;
    assert(hand_protocol_reply("{\"command\":\"STOP\",\"source\":\"camera\",\"finger\":1}", output, sizeof(output), 1U) > 0U);
    assert(strstr(output, "\"ok\":true") != NULL);
    assert(!hand.fingers[0].moving && hand.fingers[0].enabled && !hand.fingers[0].relaxed);
    assert(hand_protocol_reply("{\"command\":\"DISABLE\",\"finger\":1}", output, sizeof(output), 2U) > 0U);
    assert(!hand.fingers[0].enabled && !hand.fingers[0].relaxed);
    assert(hand_protocol_reply("{\"command\":\"RELAX\",\"finger\":1}", output, sizeof(output), 3U) > 0U);
    assert(hand.fingers[0].relaxed);

    /* Event queue preserves rapid changes and reports overflow. */
    hand_core_init(&hand, 0U);
    hand_protocol_bind(&hand);
    hand.gesture_playing = true;
    hand_protocol_poll_events(7U);
    hand_core_estop(&hand);
    hand_protocol_poll_events(8U);
    bool cancelled = false;
    while (hand_protocol_event(output, sizeof(output), 9U) > 0U)
    {
        cancelled = cancelled || (strstr(output, "gesture_cancelled") != NULL && strstr(output, "estop") != NULL);
    }
    assert(cancelled);
    hand_core_init(&hand, 0U);
    hand_protocol_bind(&hand);
    for (unsigned tick = 0U; tick < 4U; ++tick)
    {
        hand.fingers[0].available = !hand.fingers[0].available;
        hand.fingers[1].available = !hand.fingers[1].available;
        hand_protocol_poll_events(tick);
    }
    unsigned drained = 0U;
    while (hand_protocol_event(output, sizeof(output), 10U) > 0U)
    {
        ++drained;
    }
    assert(drained == 8U);
    assert(hand_protocol_event(output, sizeof(output), 10U) == 0U);
    for (unsigned tick = 0U; tick < 20U; ++tick)
    {
        hand.estop = !hand.estop;
        hand_protocol_poll_events(tick);
    }
    assert(hand_protocol_event(output, sizeof(output), 30U) > 0U);
    assert(strstr(output, "event_queue_overflow") != NULL);
    puts("PASS protocol: full command matrix, calibration shapes, gestures, scopes, camera keepalive, events");
    return 0;
}
