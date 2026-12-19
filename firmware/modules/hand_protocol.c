/* Fixed-arena JSON validation and complete controller protocol responder. */
#include "hand_protocol.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "cJSON.h"
#include "hand_poses.h"
#include "app_config.h"

#define PROTOCOL_MAX_LINE (768U)
#define PROTOCOL_ARENA_BYTES (16384U)
static union
{
    max_align_t alignment;
    unsigned char bytes[PROTOCOL_ARENA_BYTES];
} parse_arena;
static size_t arena_used;
static hand_core_t *controller;
/* Platform snapshot bridge; returns no credentials and performs no networking. */
extern void hand_network_status(bool *connected, char ip[16]);
extern void hand_network_diagnostics(int *reason, char error[48]);
static hand_pose_t pose_library[HAND_POSE_CAPACITY];
static bool poses_initialized;
static hand_core_t reported;

#define EVENT_QUEUE_CAPACITY (16U)
typedef struct
{
    char event[28];
    char reason[24];
    uint8_t finger;
    bool active;
    bool has_active;
    uint32_t timestamp_ms;
} hand_event_item_t;
static hand_event_item_t event_queue[EVENT_QUEUE_CAPACITY];
static size_t event_head;
static size_t event_tail;
static size_t event_count;
static uint32_t event_dropped;

static const char * const FINGER_NAMES[HAND_FINGERS] = {"Thumb", "Index", "Middle", "Ring", "Little"};
static const char * const MODE_NAMES[] = {"SAFE", "MANUAL", "CAMERA", "GESTURE", "DIGITAL_TWIN", "CALIBRATION"};

static const char *human_message(const char *code)
{
    if (strcmp(code, "OK") == 0) return "ok";
    if (strcmp(code, "INVALID_JSON") == 0) return "request must be a JSON object";
    if (strcmp(code, "INVALID_COMMAND") == 0) return "command must be a non-empty string";
    if (strcmp(code, "INVALID_ARGUMENT") == 0) return "invalid argument";
    if (strcmp(code, "OUT_OF_RANGE") == 0) return "value outside calibrated limits";
    if (strcmp(code, "UNKNOWN_FINGER") == 0) return "finger must be 1..5";
    if (strcmp(code, "DISABLED") == 0) return "finger is disabled or relaxed";
    if (strcmp(code, "FAULT_ACTIVE") == 0) return "fault or emergency stop is active";
    if (strcmp(code, "WRONG_MODE") == 0) return "command source is not active in this mode";
    if (strcmp(code, "SOURCE_NOT_ALLOWED") == 0) return "source may not run this command";
    if (strcmp(code, "NOT_CALIBRATED") == 0) return "calibration required";
    if (strcmp(code, "LIMIT_VIOLATION") == 0) return "violates mechanical limits";
    if (strcmp(code, "STORAGE_FULL") == 0) return "gesture storage is full";
    if (strcmp(code, "NOT_FOUND") == 0) return "item not found";
    if (strcmp(code, "NOT_READY") == 0) return "finger is not ready";
    if (strcmp(code, "BUSY") == 0) return "finger is moving";
    if (strcmp(code, "UNKNOWN_COMMAND") == 0) return "command is not supported";
    if (strcmp(code, "FRAME_TOO_LONG") == 0) return "line exceeds 768 bytes";
    return "error";
}

/* Escape a string for embedding inside JSON quotes; bounded and NUL-terminated. */
static void json_escape(const char *source, char *destination, size_t capacity)
{
    if ((destination == NULL) || (capacity == 0U))
    {
        return;
    }
    size_t used = 0U;
    if (source != NULL)
    {
        for (size_t index = 0U; (source[index] != '\0') && (used + 7U < capacity); ++index)
        {
            const unsigned char byte = (unsigned char)source[index];
            if ((byte == '"') || (byte == '\\'))
            {
                destination[used++] = '\\';
                destination[used++] = (char)byte;
            }
            else if ((byte == '\n') || (byte == '\r') || (byte == '\t'))
            {
                destination[used++] = '\\';
                destination[used++] = byte == '\n' ? 'n' : (byte == '\r' ? 'r' : 't');
            }
            else if (byte < 0x20U)
            {
                (void)snprintf(destination + used, capacity - used, "\\u%04x", (unsigned)byte);
                used += 6U;
            }
            else
            {
                destination[used++] = (char)byte;
            }
        }
    }
    destination[used] = '\0';
}

static void copy_text(char *destination, size_t capacity, const char *source)
{
    if ((destination == NULL) || (capacity == 0U))
    {
        return;
    }
    if (source == NULL)
    {
        destination[0] = '\0';
        return;
    }
    (void)snprintf(destination, capacity, "%s", source);
}

static void push_event_item(const char *name, uint8_t finger_id, bool active, bool has_active, uint32_t now_ms)
{
    if (event_count >= EVENT_QUEUE_CAPACITY)
    {
        event_head = (event_head + 1U) % EVENT_QUEUE_CAPACITY;
        --event_count;
        if (event_dropped < UINT32_MAX)
        {
            ++event_dropped;
        }
    }
    hand_event_item_t *slot = &event_queue[event_tail];
    const int n = snprintf(slot->event, sizeof(slot->event), "%s", name);
    if ((n < 0) || ((size_t)n >= sizeof(slot->event)))
    {
        return;
    }
    slot->reason[0] = '\0';
    if ((strcmp(name, "gesture_cancelled") == 0) && (controller != NULL))
    {
        copy_text(slot->reason, sizeof(slot->reason), controller->gesture_cancel_reason);
    }
    slot->finger = finger_id;
    slot->active = active;
    slot->has_active = has_active;
    slot->timestamp_ms = now_ms;
    event_tail = (event_tail + 1U) % EVENT_QUEUE_CAPACITY;
    ++event_count;
}

void hand_protocol_poll_events(uint32_t now_ms)
{
    if (controller == NULL)
    {
        return;
    }
    if (reported.estop != controller->estop)
    {
        reported.estop = controller->estop;
        push_event_item(reported.estop ? "estop" : "estop_cleared", 0U, reported.estop, true, now_ms);
    }
    if (reported.camera_lost != controller->camera_lost)
    {
        reported.camera_lost = controller->camera_lost;
        push_event_item(reported.camera_lost ? "camera_link_lost" : "camera_link_restored",
                        0U, reported.camera_lost, true, now_ms);
    }
    if (reported.gesture_playing != controller->gesture_playing)
    {
        reported.gesture_playing = controller->gesture_playing;
        push_event_item(reported.gesture_playing ? "gesture_started" :
            (controller->gesture_cancel_reason[0] != '\0' ? "gesture_cancelled" : "gesture_finished"),
                        0U, reported.gesture_playing, true, now_ms);
    }
    if (reported.mode != controller->mode)
    {
        reported.mode = controller->mode;
        push_event_item("mode_change", 0U, false, false, now_ms);
    }
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *old = &reported.fingers[index];
        const hand_finger_t *current = &controller->fingers[index];
        const uint8_t fid = (uint8_t)(index + 1U);
        if (old->available != current->available)
        {
            old->available = current->available;
            push_event_item("finger_presence", fid, current->available, true, now_ms);
        }
        if (old->fault != current->fault)
        {
            old->fault = current->fault;
            if (current->available && current->fault)
            {
                push_event_item("finger_fault", fid, true, true, now_ms);
            }
        }
        if (!current->available)
        {
            old->warning = current->warning;
            old->contact = current->contact;
            old->limit = current->limit;
            continue;
        }
        if (old->warning != current->warning)
        {
            old->warning = current->warning;
            push_event_item("finger_warning", fid, current->warning, true, now_ms);
        }
        if (old->contact != current->contact)
        {
            old->contact = current->contact;
            push_event_item(current->contact ? "contact_on" : "contact_off", fid, current->contact, true, now_ms);
        }
        if (old->limit != current->limit)
        {
            old->limit = current->limit;
            push_event_item(current->limit ? "limit_triggered" : "limit_cleared", fid, current->limit, true, now_ms);
        }
    }
}

size_t hand_protocol_event(char *output, size_t capacity, uint32_t now_ms)
{
    if ((controller == NULL) || (output == NULL) || (capacity == 0U))
    {
        return 0U;
    }
    hand_protocol_poll_events(now_ms);
    if (event_dropped != 0U)
    {
        const int length = snprintf(output, capacity,
            "{\"type\":\"event\",\"event\":\"event_queue_overflow\",\"finger\":null,\"timestamp_ms\":%lu,\"dropped\":%lu,\"message\":\"Oldest events dropped\"}\n",
            (unsigned long)now_ms, (unsigned long)event_dropped);
        if ((length < 0) || ((size_t)length >= capacity))
        {
            return 0U;
        }
        event_dropped = 0U;
        return (size_t)length;
    }
    if (event_count == 0U)
    {
        return 0U;
    }
    const hand_event_item_t *item = &event_queue[event_head];
    char finger_json[12] = "null";
    if (item->finger != 0U)
    {
        const int fcount = snprintf(finger_json, sizeof(finger_json), "%u", (unsigned)item->finger);
        if ((fcount < 0) || ((size_t)fcount >= sizeof(finger_json)))
        {
            return 0U;
        }
    }
    char reason_json[64];
    json_escape(item->reason, reason_json, sizeof(reason_json));
    int count = 0;
    if (!item->has_active)
    {
        count = snprintf(output, capacity,
            "{\"type\":\"event\",\"event\":\"%s\",\"finger\":%s,\"timestamp_ms\":%lu,\"message\":\"Mode changed\"}\n",
            item->event, finger_json, (unsigned long)item->timestamp_ms);
    }
    else
    {
        const char *message = strcmp(item->event, "estop") == 0 ? "Emergency stop latched" :
            (strcmp(item->event, "estop_cleared") == 0 ? "Emergency stop cleared" :
            (strcmp(item->event, "mode_change") == 0 ? "Mode changed" :
            (strcmp(item->event, "gesture_started") == 0 ? "Gesture started" :
            (strcmp(item->event, "gesture_finished") == 0 ? "Gesture finished" :
            (strcmp(item->event, "gesture_cancelled") == 0 ? "Gesture cancelled" :
            (strcmp(item->event, "camera_link_lost") == 0 ? "Camera command timeout" :
            (strcmp(item->event, "camera_link_restored") == 0 ? "Camera control restored" :
            (strcmp(item->event, "finger_presence") == 0 ? (item->active ? "finger attached" : "finger detached") :
            (strcmp(item->event, "finger_fault") == 0 ? "overcurrent fault" :
            (strcmp(item->event, "finger_warning") == 0 ? "overcurrent warning" :
            (strcmp(item->event, "contact_on") == 0 ? "contact detected" :
            (strcmp(item->event, "contact_off") == 0 ? "contact released" :
            (strcmp(item->event, "limit_triggered") == 0 ? "limit switch triggered; motion stopped" :
            (strcmp(item->event, "limit_cleared") == 0 ? "limit switch released" : "State changed"))))))))))))));
        count = snprintf(output, capacity,
            "{\"type\":\"event\",\"event\":\"%s\",\"finger\":%s,\"timestamp_ms\":%lu,\"message\":\"%s\",\"active\":%s,\"reason\":\"%s\"}\n",
            item->event, finger_json, (unsigned long)item->timestamp_ms, message,
            item->active ? "true" : "false", reason_json);
    }
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    event_head = (event_head + 1U) % EVENT_QUEUE_CAPACITY;
    --event_count;
    return (size_t)count;
}

static hand_cal_save_fn cal_save_hook;

void hand_protocol_set_cal_save_hook(hand_cal_save_fn hook)
{
    cal_save_hook = hook;
}

void hand_protocol_bind(hand_core_t *hand)
{
    controller = hand;
    memset(&reported, 0, sizeof(reported));
    event_head = 0U;
    event_tail = 0U;
    event_count = 0U;
    event_dropped = 0U;
    if (hand != NULL)
    {
        reported = *hand;
    }
    if (!poses_initialized)
    {
        hand_poses_init(pose_library);
        poses_initialized = true;
    }
}

static size_t serialize_config(char *output, size_t capacity, const char *id_json)
{
    static const int servo_gpios[HAND_FINGERS] = APP_SERVO_GPIOS;
    static const int current_gpios[HAND_FINGERS] = APP_CURRENT_GPIOS;
    static const int input_gpios[HAND_FINGERS] = APP_INPUT_GPIOS;
    uint32_t available_count = 0U;
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        available_count += controller->fingers[index].available ? 1U : 0U;
    }
    int count = snprintf(output, capacity,
        "{\"type\":\"config\",\"id\":%s,\"firmware\":\"1.0.0\","
        "\"mcu\":\"Espressif ESP32-C6 (ESP32-C6-MINI-1-N4)\",\"board\":\"PCB Cupid Glyph C6 (GD002)\","
        "\"finger_count\":5,\"finger_select_mode\":\"%s\",\"attached_fingers\":%lu,"
        "\"configured_fingers\":5,\"simulated\":false,\"controller_ready\":true,"
        "\"adc\":{\"resolution_bits\":12,\"full_scale_volts\":1.9,\"attenuation_db\":6.0,\"max_count\":4095},"
        "\"wiring\":{\"led_gpio\":%d,\"i2c_available\":false,\"shunt_bank_ohms\":0.56583124,"
        "\"cs_series_ohms\":1000.0,\"servo_gpio\":[%d,%d,%d,%d,%d],"
        "\"current_gpio\":[%d,%d,%d,%d,%d],\"input_gpio\":[%d,%d,%d,%d,%d]},\"fingers\":[",
        id_json, controller->manual_selection ? "manual" : "auto", (unsigned long)available_count,
        APP_LED_GPIO, servo_gpios[0], servo_gpios[1], servo_gpios[2], servo_gpios[3], servo_gpios[4],
        current_gpios[0], current_gpios[1], current_gpios[2], current_gpios[3], current_gpios[4],
        input_gpios[0], input_gpios[1], input_gpios[2], input_gpios[3], input_gpios[4]);
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    size_t used = (size_t)count;
    for (uint32_t index = 0U; (index < HAND_FINGERS) && (used < capacity); ++index)
    {
        const hand_finger_t *finger = &controller->fingers[index];
        const hand_defaults_t *defaults = &hand_defaults[index];
        const bool calibrated = finger->open_calibrated && finger->closed_calibrated;
        count = snprintf(output + used, capacity - used,
            "%s{\"id\":%u,\"name\":\"%s\",\"available\":%s,\"calibrated\":%s,"
            "\"servo_gpio\":%d,\"current_gpio\":%d,\"input_gpio\":%d,"
            "\"pwm_frequency_hz\":50,\"pwm_resolution_bits\":14,\"pulse_min_us\":500,\"pulse_max_us\":2500,"
            "\"servo_inverted\":false,\"min_angle\":%.3f,\"max_angle\":%.3f,"
            "\"open_angle\":%.3f,\"closed_angle\":%.3f,\"speed_limit\":%.3f,"
            "\"max_speed\":%.3f,\"max_accel\":%.3f,\"max_jerk\":%.3f,"
            "\"shunt_ohms\":0.56583124,\"adc_gain\":1.0,\"adc_offset_v\":0.0,"
            "\"contact_delta_a\":%.3f,\"warn_current_a\":%.3f,\"max_current_a\":%.3f,"
            "\"force_calibrated\":%s}",
            index == 0U ? "" : ",", (unsigned)(index + 1U), FINGER_NAMES[index],
            finger->available ? "true" : "false", calibrated ? "true" : "false",
            servo_gpios[index], current_gpios[index], input_gpios[index],
            (double)finger->min_deg, (double)finger->max_deg, (double)finger->open_deg,
            (double)finger->closed_deg, (double)(finger->speed_deg_s * hand_grip_speed_scale(finger->grip)),
            (double)defaults->max_speed_deg_s, (double)defaults->max_accel_deg_s2,
            (double)defaults->max_jerk_deg_s3, (double)defaults->contact_delta_a,
            (double)defaults->warn_a, (double)defaults->max_a,
            finger->force_calibrated ? "true" : "false");
        if ((count < 0) || ((size_t)count >= capacity - used))
        {
            return 0U;
        }
        used += (size_t)count;
    }
    if (capacity - used < 4U)
    {
        return 0U;
    }
    memcpy(output + used, "]}\n", 4U);
    return used + 3U;
}

static size_t serialize_gestures(char *output, size_t capacity, const char *id_json, uint32_t now_ms)
{
    char active_json[64];
    json_escape(controller->active_gesture, active_json, sizeof(active_json));
    int count = snprintf(output, capacity,
        "{\"type\":\"gestures\",\"id\":%s,\"active\":\"%s\",\"playing\":%s,\"gestures\":[",
        id_json, active_json, controller->gesture_playing ? "true" : "false");
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    size_t used = (size_t)count;
    bool first = true;
    for (uint32_t index = 0U; (index < HAND_POSE_CAPACITY) && (used < capacity); ++index)
    {
        if (!pose_library[index].occupied)
        {
            continue;
        }
        const hand_pose_t *pose = &pose_library[index];
        count = snprintf(output + used, capacity - used,
            "%s{\"name\":\"%s\",\"keyframes\":1,\"fractions\":[%.4f,%.4f,%.4f,%.4f,%.4f],\"builtin\":%s}",
            first ? "" : ",", pose->name, (double)pose->fractions[0], (double)pose->fractions[1],
            (double)pose->fractions[2], (double)pose->fractions[3], (double)pose->fractions[4],
            index < 6U ? "true" : "false");
        if ((count < 0) || ((size_t)count >= capacity - used))
        {
            return 0U;
        }
        used += (size_t)count;
        first = false;
    }
    if (capacity - used < 4U)
    {
        return 0U;
    }
    memcpy(output + used, "]}\n", 4U);
    (void)now_ms;
    return used + 3U;
}

size_t hand_protocol_telemetry(char *output, size_t capacity, uint32_t now_ms)
{
    if ((controller == NULL) || (output == NULL) || (capacity == 0U) ||
        ((unsigned)controller->mode >= sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0])))
    {
        return 0U;
    }
    static const int servo_gpios[HAND_FINGERS] = APP_SERVO_GPIOS;
    static const int current_gpios[HAND_FINGERS] = APP_CURRENT_GPIOS;
    static const int input_gpios[HAND_FINGERS] = APP_INPUT_GPIOS;
    uint32_t available_count = 0U;
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        available_count += controller->fingers[index].available ? 1U : 0U;
    }
    bool wifi_connected = false;
    char wifi_ip[16] = {0};
    hand_network_status(&wifi_connected, wifi_ip);
    int wifi_reason = 0;
    char wifi_err[48] = {0};
    hand_network_diagnostics(&wifi_reason, wifi_err);
    char estop_reason_json[96];
    char active_gesture_json[64];
    json_escape(controller->estop_reason, estop_reason_json, sizeof(estop_reason_json));
    json_escape(controller->active_gesture, active_gesture_json, sizeof(active_gesture_json));
    char estop_reason_field[112];
    if (controller->estop)
    {
        (void)snprintf(estop_reason_field, sizeof(estop_reason_field), "\"%s\"", estop_reason_json);
    }
    else
    {
        copy_text(estop_reason_field, sizeof(estop_reason_field), "null");
    }
    int count = snprintf(output, capacity,
        "{\"type\":\"telemetry\",\"protocol\":1,\"firmware\":\"1.0.0\","
        "\"board\":\"PCB Cupid Glyph C6 (GD002)\",\"mcu\":\"Espressif ESP32-C6 (ESP32-C6-MINI-1-N4)\","
        "\"simulated\":false,\"controller_ready\":true,\"wifi_connected\":%s,\"wifi_ip\":\"%s\",\"wifi_reason\":%d,\"wifi_err\":\"%s\",\"timestamp_ms\":%lu,\"mode\":\"%s\","
        "\"estop\":%s,\"estop_reason\":%s,\"camera_link_lost\":%s,\"position_feedback_available\":false,"
        "\"position_feedback_source\":\"none\",\"finger_select_mode\":\"%s\","
        "\"camera_loss_behavior\":\"%s\",\"gesture_playing\":%s,\"active_gesture\":\"%s\","
        "\"attached_fingers\":%lu,\"configured_fingers\":5,\"fingers\":[",
        wifi_connected ? "true" : "false", wifi_ip, wifi_reason, wifi_err,
        (unsigned long)now_ms, MODE_NAMES[controller->mode], controller->estop ? "true" : "false",
        estop_reason_field, controller->camera_lost ? "true" : "false",
        controller->manual_selection ? "manual" : "auto", controller->camera_stop ? "stop" : "hold",
        controller->gesture_playing ? "true" : "false", active_gesture_json, (unsigned long)available_count);
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    size_t used = (size_t)count;
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        const hand_finger_t *finger = &controller->fingers[index];
        const hand_defaults_t *defaults = &hand_defaults[index];
        const float speed_scale = hand_grip_speed_scale(finger->grip);
        const float current_scale = hand_grip_current_scale(finger->grip);
        const float effective_max = defaults->max_a * current_scale;
        const bool calibrated = finger->open_calibrated && finger->closed_calibrated;
        const bool displayed_fault = finger->available && finger->fault;
        char current_json[32] = "null";
        if (finger->current_valid)
        {
            const int formatted = snprintf(current_json, sizeof(current_json), "%.6f", (double)finger->current_a);
            if ((formatted < 0) || ((size_t)formatted >= sizeof(current_json)))
            {
                return 0U;
            }
        }
        char force_json[48] = "null";
        if (finger->current_valid && finger->force_calibrated)
        {
            const double force_n = (double)fmaxf(0.0F,
                finger->force_n_per_a * finger->current_a + finger->force_offset_n);
            const int formatted = snprintf(force_json, sizeof(force_json), "%.6f", force_n);
            if ((formatted < 0) || ((size_t)formatted >= sizeof(force_json)))
            {
                return 0U;
            }
        }
        char sample_age_json[24] = "null";
        if (finger->has_sample)
        {
            const int formatted = snprintf(sample_age_json, sizeof(sample_age_json), "%lu",
                (unsigned long)(now_ms - finger->sample_ms));
            if ((formatted < 0) || ((size_t)formatted >= sizeof(sample_age_json)))
            {
                return 0U;
            }
        }
        const float deviation_a = finger->current_valid ? fmaxf(0.0F, finger->current_a - finger->baseline_a) : 0.0F;
        const float load_span = fmaxf(1.0e-4F, effective_max - finger->baseline_a);
        const float load_level = fminf(1.0F, deviation_a / load_span);
        const char *profile_name = finger->profile == HAND_LINEAR ? "linear" :
            (finger->profile == HAND_TRAPEZOID ? "trapezoid" : "scurve");
        const char *grip_name = finger->grip == HAND_GRIP_GENTLE ? "gentle" :
            (finger->grip == HAND_GRIP_FIRM ? "firm" : "normal");
        const char *fault_code = !finger->available ? "NONE" : (displayed_fault ? "OVERCURRENT" : "NONE");
        const char *calibration_status = !finger->available ? "detached" : (calibrated ? "calibrated" : "uncalibrated");
        count = snprintf(output + used, capacity - used,
            "%s{\"id\":%u,\"name\":\"%s\",\"configured\":true,\"attached\":%s,\"selected\":%s,"
            "\"available\":%s,\"enabled\":%s,\"relaxed\":%s,\"fault\":%s,\"fault_code\":\"%s\","
            "\"calibrated\":%s,\"calibration_status\":\"%s\",\"open_calibrated\":%s,"
            "\"closed_calibrated\":%s,\"baseline_calibrated\":%s,\"moving\":%s,"
            "\"position_feedback\":\"open_loop_trajectory\",\"estimated_position\":%.3f,"
            "\"commanded_position\":%.3f,\"target_position\":%.3f,\"current\":%s,"
            "\"limit_switch\":%s,\"limit_triggered\":%s,\"limit_direction\":%d,"
            "\"contact_detected\":%s,\"overcurrent_warning\":%s,\"estimated_force_n\":%s,"
            "\"force_calibrated\":%s,\"min_angle\":%.3f,\"max_angle\":%.3f,"
            "\"open_angle\":%.3f,\"closed_angle\":%.3f,\"speed_limit\":%.3f,"
            "\"servo_gpio\":%d,\"current_gpio\":%d,\"input_gpio\":%d,"
            "\"raw_adc\":%u,\"filtered_adc\":%.4f,\"shunt_voltage\":%.6f,\"sample_age_ms\":%s,"
            "\"sample_valid\":%s,\"auxiliary_sample_age_ms\":%s,\"peak_current\":%.6f,"
            "\"baseline_current\":%.6f,\"idle_current\":%.6f,\"movement_current\":%.6f,"
            "\"current_deviation\":%.6f,\"load_level\":%.6f,\"max_current\":%.6f,"
            "\"motion_profile\":\"%s\",\"grip_profile\":\"%s\"}",
            index == 0U ? "" : ",", (unsigned)(index + 1U), FINGER_NAMES[index],
            finger->attached ? "true" : "false", finger->selected ? "true" : "false",
            finger->available ? "true" : "false", finger->enabled ? "true" : "false",
            finger->relaxed ? "true" : "false", displayed_fault ? "true" : "false", fault_code,
            calibrated ? "true" : "false", calibration_status,
            finger->open_calibrated ? "true" : "false", finger->closed_calibrated ? "true" : "false",
            finger->baseline_calibrated ? "true" : "false", finger->moving ? "true" : "false",
            (double)finger->commanded_deg, (double)finger->commanded_deg, (double)finger->target_deg,
            current_json, finger->input_low ? "true" : "false", finger->limit ? "true" : "false",
            (int)finger->limit_direction, finger->contact ? "true" : "false",
            finger->warning ? "true" : "false", force_json, finger->force_calibrated ? "true" : "false",
            (double)finger->min_deg, (double)finger->max_deg, (double)finger->open_deg,
            (double)finger->closed_deg, (double)(finger->speed_deg_s * speed_scale),
            servo_gpios[index], current_gpios[index], input_gpios[index],
            (unsigned)finger->raw_adc, (double)finger->filtered_adc, (double)finger->shunt_voltage,
            sample_age_json, finger->current_valid && finger->has_sample ? "true" : "false",
            sample_age_json, (double)finger->peak_a, (double)finger->baseline_a,
            (double)defaults->idle_a, (double)finger->movement_a,
            (double)deviation_a, (double)load_level, (double)effective_max,
            profile_name, grip_name);
        if ((count < 0) || ((size_t)count >= capacity - used))
        {
            return 0U;
        }
        used += (size_t)count;
    }
    if (capacity - used < 4U)
    {
        return 0U;
    }
    static const char *const LED_PATTERN_NAMES[] = {"off", "solid", "rainbow", "chase", "pulse", "status"};
    const hand_led_ring_t *led = &controller->led_ring;
    const char *led_pattern = ((unsigned)led->pattern < 6U) ? LED_PATTERN_NAMES[led->pattern] : "solid";
    count = snprintf(output + used, capacity - used,
        "],\"inputs\":[%s,%s,%s,%s,%s],"
        "\"led_ring\":{\"count\":%u,\"gpio\":%d,\"enabled\":%s,\"pattern\":\"%s\",\"r\":%u,\"g\":%u,\"b\":%u,\"brightness\":%u}}\n",
        controller->fingers[0].input_low ? "true" : "false",
        controller->fingers[1].input_low ? "true" : "false",
        controller->fingers[2].input_low ? "true" : "false",
        controller->fingers[3].input_low ? "true" : "false",
        controller->fingers[4].input_low ? "true" : "false",
        (unsigned)APP_RING_LED_COUNT, APP_LED_GPIO,
        led->enabled ? "true" : "false", led_pattern,
        (unsigned)led->r, (unsigned)led->g, (unsigned)led->b, (unsigned)led->brightness);
    if ((count < 0) || ((size_t)count >= capacity - used))
    {
        return 0U;
    }
    return used + (size_t)count;
}

/* cJSON allocations are bounded to one request lifetime; no system heap use. */
static void *hand_protocol_allocate(size_t size)
{
    const size_t alignment = _Alignof(max_align_t);
    const size_t offset = (arena_used + alignment - 1U) / alignment * alignment;
    if ((offset > PROTOCOL_ARENA_BYTES) || (size > PROTOCOL_ARENA_BYTES - offset))
    {
        return NULL;
    }
    arena_used = offset + size;
    return &parse_arena.bytes[offset];
}

/* Preserve the exact JSON token for top-level id, including large integers. */
static bool hand_protocol_copy_id(const char *line, size_t length, char *id, size_t capacity)
{
    unsigned depth = 0U;
    bool found = false;
    for (size_t index = 0U; index < length; ++index)
    {
        if (line[index] == '"')
        {
            const size_t start = index++;
            while (index < length)
            {
                if (line[index] == '\\')
                {
                    index += 2U;
                    continue;
                }
                if (line[index] == '"')
                {
                    break;
                }
                ++index;
            }
            if ((depth == 1U) && (index - start == 3U) &&
                (line[start + 1U] == 'i') && (line[start + 2U] == 'd'))
            {
                size_t cursor = index + 1U;
                while ((cursor < length) && ((line[cursor] == ' ') || (line[cursor] == '\t') || (line[cursor] == '\r')))
                {
                    ++cursor;
                }
                if ((cursor >= length) || (line[cursor] != ':'))
                {
                    continue;
                }
                ++cursor;
                while ((cursor < length) && ((line[cursor] == ' ') || (line[cursor] == '\t') || (line[cursor] == '\r')))
                {
                    ++cursor;
                }
                const size_t value_start = cursor;
                unsigned nested = 0U;
                bool quoted = false;
                for (; cursor < length; ++cursor)
                {
                    const char byte = line[cursor];
                    if (quoted && (byte == '\\'))
                    {
                        ++cursor;
                        continue;
                    }
                    if (byte == '"')
                    {
                        quoted = !quoted;
                    }
                    else if (!quoted)
                    {
                        if ((nested == 0U) && ((byte == ',') || (byte == '}')))
                        {
                            break;
                        }
                        if ((byte == '{') || (byte == '['))
                        {
                            ++nested;
                        }
                        else if ((byte == '}') || (byte == ']'))
                        {
                            --nested;
                        }
                    }
                }
                size_t end = cursor;
                while ((end > value_start) && ((line[end - 1U] == ' ') ||
                       (line[end - 1U] == '\r') || (line[end - 1U] == '\t')))
                {
                    --end;
                }
                if (found || (end - value_start >= capacity))
                {
                    return false;
                }
                memcpy(id, line + value_start, end - value_start);
                id[end - value_start] = '\0';
                found = true;
                index = cursor - 1U;
            }
        }
        else if ((line[index] == '{') || (line[index] == '['))
        {
            ++depth;
        }
        else if ((line[index] == '}') || (line[index] == ']'))
        {
            --depth;
        }
    }
    return true;
}

static void hand_protocol_release(void *pointer)
{
    (void)pointer;
}

static bool parse_int_value(const cJSON *item, int low, int high, int *value)
{
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) ||
        (item->valuedouble < (double)low) || (item->valuedouble > (double)high) ||
        (floor(item->valuedouble) != item->valuedouble) || (value == NULL))
    {
        return false;
    }
    *value = (int)item->valuedouble;
    return true;
}

static bool parse_number_value(const cJSON *item, double *value)
{
    if (!cJSON_IsNumber(item) || !isfinite(item->valuedouble) || (value == NULL))
    {
        return false;
    }
    *value = item->valuedouble;
    return true;
}

static const char *hand_result_error(hand_result_t result)
{
    switch (result)
    {
        case HAND_OK: return "OK";
        case HAND_INVALID: return "OUT_OF_RANGE";
        case HAND_NOT_READY: return "NOT_READY";
        case HAND_DISABLED: return "DISABLED";
        case HAND_FAULT: return "FAULT_ACTIVE";
        case HAND_LIMIT: return "LIMIT_VIOLATION";
        case HAND_WRONG_MODE: return "WRONG_MODE";
        default: return "INVALID_ARGUMENT";
    }
}

/* Applies one target to a candidate state, skipping uncontrollable fingers. */
static uint32_t apply_target_skip(hand_core_t *candidate, uint32_t index, float target_deg,
                                  const char **first_code)
{
    hand_finger_t *finger = &candidate->fingers[index];
    if (!finger->available)
    {
        return 0U;
    }
    if (finger->fault)
    {
        if (*first_code == NULL) *first_code = "FAULT_ACTIVE";
        return 0U;
    }
    if (!finger->enabled || finger->relaxed)
    {
        if (*first_code == NULL) *first_code = "DISABLED";
        return 0U;
    }
    if (!finger->current_valid)
    {
        if (*first_code == NULL) *first_code = "NOT_READY";
        return 0U;
    }
    const float lo = (candidate->mode == HAND_CALIBRATION) ? 0.0F : finger->min_deg;
    const float hi = (candidate->mode == HAND_CALIBRATION) ? 180.0F : finger->max_deg;
    if (!isfinite(target_deg) || (target_deg < lo) || (target_deg > hi))
    {
        if (*first_code == NULL) *first_code = "OUT_OF_RANGE";
        return 0U;
    }
    const hand_result_t result = hand_core_target(candidate, index, target_deg);
    if (result == HAND_OK)
    {
        return 1U;
    }
    if (*first_code == NULL)
    {
        *first_code = hand_result_error(result);
    }
    return 0U;
}

static bool motion_source_allowed(const hand_core_t *hand, const char *source)
{
    if (source == NULL)
    {
        return (hand->mode == HAND_MANUAL) || (hand->mode == HAND_CALIBRATION);
    }
    if (strcmp(source, "manual") == 0)
    {
        return (hand->mode == HAND_MANUAL) || (hand->mode == HAND_CALIBRATION);
    }
    if (strcmp(source, "system") == 0)
    {
        return (hand->mode != HAND_SAFE) && (hand->mode != HAND_TWIN);
    }
    if (strcmp(source, "camera") == 0)
    {
        return hand->mode == HAND_CAMERA;
    }
    if (strcmp(source, "gesture") == 0)
    {
        return hand->mode == HAND_GESTURE;
    }
    if (strcmp(source, "calibration") == 0)
    {
        return hand->mode == HAND_CALIBRATION;
    }
    if (strcmp(source, "twin") == 0)
    {
        return hand->mode == HAND_TWIN;
    }
    return false;
}

static void recompute_availability(hand_core_t *hand)
{
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        finger->available = hand->manual_selection ? finger->selected : finger->attached;
        if (!finger->available)
        {
            finger->enabled = false;
            finger->relaxed = true;
            finger->moving = false;
            finger->target_deg = finger->commanded_deg;
            finger->trajectory.position_deg = finger->commanded_deg;
            finger->trajectory.target_deg = finger->commanded_deg;
            finger->trajectory.velocity_deg_s = 0.0F;
            finger->trajectory.acceleration_deg_s2 = 0.0F;
            finger->trajectory.moving = false;
        }
    }
}

static void stop_all_trajectories(hand_core_t *hand)
{
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        hand_finger_t *finger = &hand->fingers[index];
        finger->moving = false;
        finger->gesture_speed_deg_s = 0.0F;
        finger->target_deg = finger->commanded_deg;
        finger->trajectory.position_deg = finger->commanded_deg;
        finger->trajectory.target_deg = finger->commanded_deg;
        finger->trajectory.velocity_deg_s = 0.0F;
        finger->trajectory.acceleration_deg_s2 = 0.0F;
        finger->trajectory.moving = false;
    }
}

size_t hand_protocol_reply(const char *line, char *output, size_t capacity, uint32_t now_ms)
{
    return hand_protocol_reply_admitted(line, output, capacity, now_ms, true);
}

size_t hand_protocol_reply_admitted(const char *line, char *output, size_t capacity, uint32_t now_ms, bool normal_room)
{
    if ((line == NULL) || (output == NULL) || (capacity == 0U))
    {
        return 0U;
    }
    size_t length = 0U;
    while ((length <= PROTOCOL_MAX_LINE) && (line[length] != '\0'))
    {
        ++length;
    }
    const char *error = length > PROTOCOL_MAX_LINE ? "FRAME_TOO_LONG" : "INVALID_JSON";
    cJSON_Hooks hooks = {hand_protocol_allocate, hand_protocol_release};
    cJSON_InitHooks(&hooks);
    arena_used = 0U;
    unsigned depth = 0U;
    bool in_string = false;
    bool escaped = false;
    bool depth_valid = true;
    for (size_t index = 0U; (index < length) && (length <= PROTOCOL_MAX_LINE); ++index)
    {
        const char byte = line[index];
        if (in_string)
        {
            if (escaped)
            {
                escaped = false;
            }
            else if (byte == '\\')
            {
                escaped = true;
            }
            else if (byte == '"')
            {
                in_string = false;
            }
        }
        else if (byte == '"')
        {
            in_string = true;
        }
        else if ((byte == '{') || (byte == '['))
        {
            ++depth;
            if (depth > 8U)
            {
                depth_valid = false;
                break;
            }
        }
        else if ((byte == '}') || (byte == ']'))
        {
            if (depth == 0U)
            {
                depth_valid = false;
                break;
            }
            --depth;
        }
    }
    cJSON *request = NULL;
    if ((length <= PROTOCOL_MAX_LINE) && depth_valid)
    {
        request = cJSON_ParseWithLengthOpts(line, length + 1U, NULL, 1);
    }
    char id_json[PROTOCOL_MAX_LINE + 1U] = "null";
    char command_buf[96] = "";
    const char *command = NULL;
    bool object_valid = false;
    if (cJSON_IsObject(request))
    {
        if (!hand_protocol_copy_id(line, length, id_json, sizeof(id_json)))
        {
            const int rejected = snprintf(output, capacity,
                "{\"type\":\"error\",\"id\":null,\"ok\":false,\"command\":\"\",\"code\":\"INVALID_ARGUMENT\",\"message\":\"ambiguous id\"}\n");
            cJSON_Delete(request);
            return ((rejected > 0) && ((size_t)rejected < capacity)) ? (size_t)rejected : 0U;
        }
        cJSON *item = cJSON_GetObjectItemCaseSensitive(request, "command");
        const char *raw_command = cJSON_GetStringValue(item);
        if ((raw_command == NULL) || (raw_command[0] == '\0'))
        {
            error = "INVALID_COMMAND";
        }
        else
        {
            copy_text(command_buf, sizeof(command_buf), raw_command);
            command = command_buf;
            error = "UNKNOWN_COMMAND";
            object_valid = true;
        }
    }
    const char *source = NULL;
    if (object_valid)
    {
        const cJSON *source_item = cJSON_GetObjectItemCaseSensitive(request, "source");
        if (source_item != NULL)
        {
            source = cJSON_GetStringValue(source_item);
            const bool known_source = (source != NULL) &&
                ((strcmp(source, "manual") == 0) || (strcmp(source, "system") == 0) ||
                 (strcmp(source, "camera") == 0) || (strcmp(source, "gesture") == 0) ||
                 (strcmp(source, "twin") == 0) || (strcmp(source, "calibration") == 0));
            const bool is_estop = (strcmp(command, "ESTOP") == 0) ||
                                  (strcmp(command, "EMERGENCY_STOP") == 0);
            if (!known_source && !is_estop)
            {
                command = NULL;
                error = "INVALID_ARGUMENT";
            }
        }
    }
    const bool source_missing = (source == NULL) ||
        ((request == NULL) || (cJSON_GetObjectItemCaseSensitive(request, "source") == NULL));
    const bool privileged = source_missing || ((source != NULL) &&
        ((strcmp(source, "manual") == 0) || (strcmp(source, "system") == 0)));

    bool scope[HAND_FINGERS] = {true, true, true, true, true};
    const cJSON *scope_id = object_valid ? cJSON_GetObjectItemCaseSensitive(request, "finger") : NULL;
    const cJSON *scope_ids = object_valid ? cJSON_GetObjectItemCaseSensitive(request, "fingers") : NULL;
    const bool scoped_command = (command != NULL) &&
        ((strcmp(command, "RESET_FAULT") == 0) || (strcmp(command, "SET_PROFILE") == 0) ||
         (strcmp(command, "ENABLE") == 0) || (strcmp(command, "STOP") == 0) ||
         (strcmp(command, "DISABLE") == 0) || (strcmp(command, "RELAX") == 0) ||
         (strcmp(command, "SET_GRIP_PROFILE") == 0));
    if (scoped_command && ((scope_id != NULL) || (scope_ids != NULL)))
    {
        bool valid = !((scope_id != NULL) && (scope_ids != NULL));
        memset(scope, 0, sizeof(scope));
        if (valid && (scope_id != NULL))
        {
            int value = 0;
            if (parse_int_value(scope_id, 0, 5, &value))
            {
                if (value == 0)
                {
                    memset(scope, 1, sizeof(scope));
                }
                else
                {
                    scope[value - 1] = true;
                }
            }
            else
            {
                valid = false;
            }
        }
        else if (valid && (scope_ids != NULL))
        {
            const int total = cJSON_GetArraySize(scope_ids);
            valid = cJSON_IsArray(scope_ids) && (total > 0) && (total <= (int)HAND_FINGERS);
            for (int item = 0; valid && (item < total); ++item)
            {
                int value = 0;
                if (!parse_int_value(cJSON_GetArrayItem(scope_ids, item), 1, 5, &value) || scope[value - 1])
                {
                    valid = false;
                }
                else
                {
                    scope[value - 1] = true;
                }
            }
        }
        if (!valid)
        {
            command = NULL;
            error = "INVALID_ARGUMENT";
        }
    }
    const bool safety = (command != NULL) &&
        ((strcmp(command, "STOP") == 0) || (strcmp(command, "ESTOP") == 0) ||
         (strcmp(command, "EMERGENCY_STOP") == 0) || (strcmp(command, "DISABLE") == 0) ||
         (strcmp(command, "RELAX") == 0));
    if (!normal_room && !safety)
    {
        command = NULL;
        error = "BUSY";
    }

    char value_json[64] = "";
    bool has_value = false;
    int count = 0;
    if ((command != NULL) && (strcmp(command, "PING") == 0))
    {
        if ((controller != NULL) && (source != NULL) && (strcmp(source, "camera") == 0) &&
            (controller->mode == HAND_CAMERA))
        {
            controller->camera_ms = now_ms;
            controller->camera_lost = false;
        }
        const char *mode_name = (controller != NULL &&
            (unsigned)controller->mode < sizeof(MODE_NAMES) / sizeof(MODE_NAMES[0])) ?
            MODE_NAMES[controller->mode] : "SAFE";
        count = snprintf(output, capacity,
            "{\"type\":\"pong\",\"id\":%s,\"ok\":true,\"firmware\":\"1.0.0\",\"timestamp_ms\":%lu,"
            "\"mode\":\"%s\",\"simulated\":false}\n",
            id_json, (unsigned long)now_ms, mode_name);
        goto finish;
    }
    if ((command != NULL) && (strcmp(command, "HELLO") == 0))
    {
        count = snprintf(output, capacity,
            "{\"type\":\"ack\",\"id\":%s,\"ok\":true,\"command\":\"HELLO\",\"message\":\"ready\","
            "\"protocol\":1,\"firmware\":\"1.0.0\",\"board\":\"PCB Cupid Glyph C6 (GD002)\","
            "\"mcu\":\"Espressif ESP32-C6 (ESP32-C6-MINI-1-N4)\",\"simulated\":false,"
            "\"fingers\":5,\"telemetry_period_ms\":100,\"controller_ready\":true}\n", id_json);
        goto finish;
    }
    if ((command != NULL) && (controller != NULL) && (strcmp(command, "GET_CONFIG") == 0))
    {
        const size_t written = serialize_config(output, capacity, id_json);
        count = written > 0U ? (int)written : -1;
        goto finish;
    }
    if ((command != NULL) && (controller != NULL) && (strcmp(command, "LIST_GESTURES") == 0))
    {
        const size_t written = serialize_gestures(output, capacity, id_json, now_ms);
        count = written > 0U ? (int)written : -1;
        goto finish;
    }

    bool acknowledged = false;
    if ((command != NULL) && (controller != NULL))
    {
        if ((strcmp(command, "ESTOP") == 0) || (strcmp(command, "EMERGENCY_STOP") == 0))
        {
            const char *reason = "emergency stop";
            const cJSON *reason_item = cJSON_GetObjectItemCaseSensitive(request, "reason");
            if (reason_item != NULL)
            {
                const char *reason_text = cJSON_GetStringValue(reason_item);
                if (reason_text == NULL)
                {
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    reason = reason_text;
                    hand_core_estop_reason(controller, reason);
                    acknowledged = true;
                }
            }
            else
            {
                hand_core_estop_reason(controller, reason);
                acknowledged = true;
            }
        }
        else if (strcmp(command, "SET_LED") == 0)
        {
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else
            {
                hand_led_ring_t next = controller->led_ring;
                bool valid = true;
                const cJSON *en_item = cJSON_GetObjectItemCaseSensitive(request, "enabled");
                const cJSON *on_item = cJSON_GetObjectItemCaseSensitive(request, "on");
                if (en_item != NULL)
                {
                    if (!cJSON_IsBool(en_item)) { valid = false; }
                    else { next.enabled = cJSON_IsTrue(en_item); }
                }
                else if (on_item != NULL)
                {
                    if (!cJSON_IsBool(on_item)) { valid = false; }
                    else { next.enabled = cJSON_IsTrue(on_item); }
                }
                const cJSON *pat_item = cJSON_GetObjectItemCaseSensitive(request, "pattern");
                if (valid && (pat_item != NULL))
                {
                    const char *pat = cJSON_GetStringValue(pat_item);
                    if (pat == NULL) { valid = false; }
                    else if (strcmp(pat, "off") == 0) { next.pattern = HAND_LED_OFF; next.enabled = false; }
                    else if (strcmp(pat, "solid") == 0) { next.pattern = HAND_LED_SOLID; }
                    else if (strcmp(pat, "rainbow") == 0) { next.pattern = HAND_LED_RAINBOW; }
                    else if (strcmp(pat, "chase") == 0) { next.pattern = HAND_LED_CHASE; }
                    else if (strcmp(pat, "pulse") == 0) { next.pattern = HAND_LED_PULSE; }
                    else if (strcmp(pat, "status") == 0) { next.pattern = HAND_LED_STATUS; }
                    else { valid = false; }
                }
                const cJSON *color_item = cJSON_GetObjectItemCaseSensitive(request, "color");
                if (valid && (color_item != NULL))
                {
                    const char *hex = cJSON_GetStringValue(color_item);
                    unsigned int rv = 0U, gv = 0U, bv = 0U;
                    if ((hex != NULL) && (hex[0] == '#') && (strlen(hex) == 7U) &&
                        (sscanf(hex + 1, "%2x%2x%2x", &rv, &gv, &bv) == 3))
                    {
                        next.r = (uint8_t)rv;
                        next.g = (uint8_t)gv;
                        next.b = (uint8_t)bv;
                    }
                    else
                    {
                        valid = false;
                    }
                }
                int val = 0;
                const cJSON *r_item = cJSON_GetObjectItemCaseSensitive(request, "r");
                const cJSON *g_item = cJSON_GetObjectItemCaseSensitive(request, "g");
                const cJSON *b_item = cJSON_GetObjectItemCaseSensitive(request, "b");
                const cJSON *br_item = cJSON_GetObjectItemCaseSensitive(request, "brightness");
                if (valid && (r_item != NULL))
                {
                    if (parse_int_value(r_item, 0, 255, &val)) { next.r = (uint8_t)val; } else { valid = false; }
                }
                if (valid && (g_item != NULL))
                {
                    if (parse_int_value(g_item, 0, 255, &val)) { next.g = (uint8_t)val; } else { valid = false; }
                }
                if (valid && (b_item != NULL))
                {
                    if (parse_int_value(b_item, 0, 255, &val)) { next.b = (uint8_t)val; } else { valid = false; }
                }
                if (valid && (br_item != NULL))
                {
                    if (parse_int_value(br_item, 0, 255, &val)) { next.brightness = (uint8_t)val; } else { valid = false; }
                }
                if (!valid)
                {
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    if (next.enabled && (next.pattern == HAND_LED_OFF))
                    {
                        next.pattern = HAND_LED_SOLID;
                    }
                    controller->led_ring = next;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "CLEAR_ESTOP") == 0)
        {
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if (!controller->estop)
            {
                acknowledged = true;
            }
            else
            {
                bool has_fault = false;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    has_fault = has_fault || (controller->fingers[index].available && controller->fingers[index].fault);
                }
                if (has_fault)
                {
                    error = "FAULT_ACTIVE";
                }
                else
                {
                    controller->estop = false;
                    controller->estop_reason[0] = '\0';
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "GET_STATUS") == 0 || strcmp(command, "GET_CURRENT") == 0)
        {
            controller->status_requested = true;
            acknowledged = true;
        }
        else if (strcmp(command, "SET_SAFE_BEHAVIOR") == 0)
        {
            const char *behavior = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "behavior"));
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if ((behavior != NULL) && ((strcmp(behavior, "hold") == 0) || (strcmp(behavior, "stop") == 0)))
            {
                controller->camera_stop = strcmp(behavior, "stop") == 0;
                acknowledged = true;
            }
            else
            {
                error = "INVALID_ARGUMENT";
            }
        }
        else if (strcmp(command, "SET_MODE") == 0)
        {
            const char *mode = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "mode"));
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if ((mode == NULL) || ((strcmp(mode, "SAFE") != 0) && (strcmp(mode, "MANUAL") != 0) &&
                     (strcmp(mode, "CAMERA") != 0) && (strcmp(mode, "CALIBRATION") != 0) &&
                     (strcmp(mode, "GESTURE") != 0) && (strcmp(mode, "DIGITAL_TWIN") != 0)))
            {
                error = "INVALID_ARGUMENT";
            }
            else if (controller->estop && (strcmp(mode, "SAFE") != 0))
            {
                error = "FAULT_ACTIVE";
            }
            else
            {
                const hand_mode_t next_mode = (strcmp(mode, "MANUAL") == 0) ? HAND_MANUAL :
                    ((strcmp(mode, "CAMERA") == 0) ? HAND_CAMERA :
                    ((strcmp(mode, "CALIBRATION") == 0) ? HAND_CALIBRATION :
                    ((strcmp(mode, "GESTURE") == 0) ? HAND_GESTURE :
                    ((strcmp(mode, "DIGITAL_TWIN") == 0) ? HAND_TWIN : HAND_SAFE))));
                if (next_mode != controller->mode)
                {
                    if (controller->gesture_playing)
                    {
                        copy_text(controller->gesture_cancel_reason,
                            sizeof(controller->gesture_cancel_reason), "mode_change");
                    }
                    controller->gesture_playing = false;
                    controller->active_gesture[0] = '\0';
                    stop_all_trajectories(controller);
                    if ((controller->mode == HAND_CALIBRATION) && (next_mode != HAND_CALIBRATION))
                    {
                        for (uint32_t i = 0U; i < HAND_FINGERS; ++i)
                        {
                            hand_finger_t *f = &controller->fingers[i];
                            if (f->commanded_deg < f->min_deg) f->commanded_deg = f->min_deg;
                            if (f->commanded_deg > f->max_deg) f->commanded_deg = f->max_deg;
                            f->target_deg = f->commanded_deg;
                            f->trajectory.position_deg = f->commanded_deg;
                            f->trajectory.target_deg = f->commanded_deg;
                        }
                    }
                    controller->mode = next_mode;
                }
                controller->camera_lost = false;
                if (controller->mode == HAND_CAMERA)
                {
                    controller->camera_ms = now_ms;
                }
                acknowledged = true;
            }
        }
        else if ((strcmp(command, "SET_FINGER_MODE") == 0) ||
                 (strcmp(command, "SET_FINGER_SELECTION") == 0) ||
                 (strcmp(command, "RESCAN_FINGERS") == 0))
        {
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if (strcmp(command, "SET_FINGER_SELECTION") == 0)
            {
                const cJSON *selection = cJSON_GetObjectItemCaseSensitive(request, "fingers");
                bool valid = cJSON_IsArray(selection) && (cJSON_GetArraySize(selection) == (int)HAND_FINGERS);
                for (uint32_t index = 0U; valid && (index < HAND_FINGERS); ++index)
                {
                    valid = cJSON_IsBool(cJSON_GetArrayItem(selection, (int)index));
                }
                if (!valid)
                {
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        controller->fingers[index].selected = cJSON_IsTrue(cJSON_GetArrayItem(selection, (int)index));
                    }
                    controller->manual_selection = true;
                    recompute_availability(controller);
                    uint32_t count_available = 0U;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        count_available += controller->fingers[index].available ? 1U : 0U;
                    }
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)count_available);
                    has_value = true;
                    acknowledged = true;
                }
            }
            else if (strcmp(command, "SET_FINGER_MODE") == 0)
            {
                const char *mode = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "mode"));
                if ((mode == NULL) || ((strcmp(mode, "auto") != 0) && (strcmp(mode, "manual") != 0)))
                {
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    controller->manual_selection = strcmp(mode, "manual") == 0;
                    recompute_availability(controller);
                    uint32_t count_available = 0U;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        count_available += controller->fingers[index].available ? 1U : 0U;
                    }
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)count_available);
                    has_value = true;
                    acknowledged = true;
                }
            }
            else
            {
                bool qualified = true;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    qualified = qualified && controller->fingers[index].input_valid;
                }
                if (!qualified)
                {
                    error = "BUSY";
                }
                else
                {
                    controller->manual_selection = false;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        hand_finger_t *finger = &controller->fingers[index];
                        finger->attached = finger->input_low;
                        finger->limit = false;
                        finger->limit_direction = 0;
                    }
                    recompute_availability(controller);
                    uint32_t count_available = 0U;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        count_available += controller->fingers[index].available ? 1U : 0U;
                    }
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)count_available);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "SET_PROFILE") == 0)
        {
            const char *profile = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "profile"));
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if ((profile == NULL) || ((strcmp(profile, "linear") != 0) &&
                     (strcmp(profile, "trapezoid") != 0) && (strcmp(profile, "scurve") != 0)))
            {
                error = "INVALID_ARGUMENT";
            }
            else
            {
                const hand_motion_profile_t selected = strcmp(profile, "linear") == 0 ? HAND_LINEAR :
                    (strcmp(profile, "scurve") == 0 ? HAND_SCURVE : HAND_TRAPEZOID);
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    if (scope[index])
                    {
                        controller->fingers[index].profile = selected;
                    }
                }
                acknowledged = true;
            }
        }
        else if (strcmp(command, "SET_GRIP_PROFILE") == 0)
        {
            const char *profile = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "profile"));
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if ((profile == NULL) || ((strcmp(profile, "gentle") != 0) &&
                     (strcmp(profile, "normal") != 0) && (strcmp(profile, "firm") != 0)))
            {
                error = "INVALID_ARGUMENT";
            }
            else
            {
                const hand_grip_t selected = strcmp(profile, "gentle") == 0 ? HAND_GRIP_GENTLE :
                    (strcmp(profile, "firm") == 0 ? HAND_GRIP_FIRM : HAND_GRIP_NORMAL);
                uint32_t applied = 0U;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    if (scope[index])
                    {
                        controller->fingers[index].grip = selected;
                        ++applied;
                    }
                }
                (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                has_value = true;
                acknowledged = true;
            }
        }
        else if (strcmp(command, "SET_SPEED") == 0)
        {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
            const cJSON *speed_item = cJSON_GetObjectItemCaseSensitive(request, "speed");
            const cJSON *accel_item = cJSON_GetObjectItemCaseSensitive(request, "accel");
            const cJSON *jerk_item = cJSON_GetObjectItemCaseSensitive(request, "jerk");
            int finger_id = 0;
            double speed = 0.0;
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if (!parse_int_value(id, 1, 5, &finger_id) || !parse_number_value(speed_item, &speed))
            {
                error = "INVALID_ARGUMENT";
            }
            else if (!controller->fingers[finger_id - 1].available)
            {
                error = "NOT_READY";
            }
            else if ((speed <= 0.0) || (speed > (double)hand_defaults[finger_id - 1].max_speed_deg_s))
            {
                error = "OUT_OF_RANGE";
            }
            else if ((accel_item != NULL) != (jerk_item != NULL))
            {
                error = "INVALID_ARGUMENT";
            }
            else
            {
                double accel = (double)hand_defaults[finger_id - 1].accel_deg_s2;
                double jerk = (double)hand_defaults[finger_id - 1].jerk_deg_s3;
                bool valid = true;
                if (accel_item != NULL)
                {
                    if (!parse_number_value(accel_item, &accel) || !parse_number_value(jerk_item, &jerk))
                    {
                        error = "INVALID_ARGUMENT";
                        valid = false;
                    }
                    else if ((accel <= 0.0) || (accel > (double)hand_defaults[finger_id - 1].max_accel_deg_s2) ||
                             (jerk <= 0.0) || (jerk > (double)hand_defaults[finger_id - 1].max_jerk_deg_s3))
                    {
                        error = "OUT_OF_RANGE";
                        valid = false;
                    }
                }
                if (valid)
                {
                    hand_finger_t *finger = &controller->fingers[finger_id - 1];
                    finger->speed_deg_s = (float)speed;
                    finger->accel_deg_s2 = (float)accel;
                    finger->jerk_deg_s3 = (float)jerk;
                    (void)snprintf(value_json, sizeof(value_json), "%.4f", speed);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "ENABLE") == 0)
        {
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (controller->mode == HAND_SAFE)
            {
                error = "WRONG_MODE";
            }
            else
            {
                const char *first_code = NULL;
                uint32_t applied = 0U;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    if (!scope[index])
                    {
                        continue;
                    }
                    hand_finger_t *finger = &controller->fingers[index];
                    if (!finger->available)
                    {
                        continue;
                    }
                    if (finger->fault)
                    {
                        if (first_code == NULL) first_code = "FAULT_ACTIVE";
                        continue;
                    }
                    if (!finger->input_valid || !finger->current_valid)
                    {
                        if (first_code == NULL) first_code = "NOT_READY";
                        continue;
                    }
                    finger->enabled = true;
                    finger->relaxed = false;
                    ++applied;
                }
                if (applied == 0U)
                {
                    error = first_code != NULL ? first_code : "NOT_READY";
                }
                else
                {
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if ((strcmp(command, "SET_POSITION") == 0) || (strcmp(command, "JOG") == 0))
        {
            const bool is_jog = strcmp(command, "JOG") == 0;
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
            const cJSON *angle = cJSON_GetObjectItemCaseSensitive(request, is_jog ? "delta" : "position");
            int finger_id = 0;
            double value = 0.0;
            if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (!motion_source_allowed(controller, source))
            {
                error = (source != NULL && strcmp(source, "system") == 0) ? "SOURCE_NOT_ALLOWED" : "WRONG_MODE";
            }
            else if (!parse_int_value(id, 1, 5, &finger_id) || !parse_number_value(angle, &value))
            {
                error = "INVALID_ARGUMENT";
            }
            else if (is_jog && (fabs(value) > 180.0))
            {
                error = "OUT_OF_RANGE";
            }
            else if (!is_jog && ((value < 0.0) || (value > 180.0)))
            {
                error = "OUT_OF_RANGE";
            }
            else
            {
                hand_core_t candidate = *controller;
                const uint32_t index = (uint32_t)(finger_id - 1);
                float target = (float)value;
                if (is_jog)
                {
                    const float jog_lo = (candidate.mode == HAND_CALIBRATION) ? 0.0F : candidate.fingers[index].min_deg;
                    const float jog_hi = (candidate.mode == HAND_CALIBRATION) ? 180.0F : candidate.fingers[index].max_deg;
                    target += candidate.fingers[index].target_deg;
                    if (target < jog_lo) target = jog_lo;
                    if (target > jog_hi) target = jog_hi;
                }
                const char *code = NULL;
                if (apply_target_skip(&candidate, index, target, &code) == 1U)
                {
                    if (source != NULL && strcmp(source, "camera") == 0)
                    {
                        candidate.camera_ms = now_ms;
                        candidate.camera_lost = false;
                    }
                    *controller = candidate;
                    (void)snprintf(value_json, sizeof(value_json), "%.4f", (double)target);
                    has_value = true;
                    acknowledged = true;
                }
                else
                {
                    error = code != NULL ? code : "NOT_READY";
                }
            }
        }
        else if (strcmp(command, "SET_POSITIONS") == 0)
        {
            const cJSON *positions = cJSON_GetObjectItemCaseSensitive(request, "positions");
            bool valid = cJSON_IsArray(positions) && (cJSON_GetArraySize(positions) == (int)HAND_FINGERS);
            for (uint32_t index = 0U; valid && (index < HAND_FINGERS); ++index)
            {
                double value = 0.0;
                valid = parse_number_value(cJSON_GetArrayItem(positions, (int)index), &value);
            }
            if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (!motion_source_allowed(controller, source))
            {
                error = (source != NULL && strcmp(source, "system") == 0) ? "SOURCE_NOT_ALLOWED" : "WRONG_MODE";
            }
            else if (!valid)
            {
                error = "INVALID_ARGUMENT";
            }
            else
            {
                hand_core_t candidate = *controller;
                bool in_range = true;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    const hand_finger_t *finger = &candidate.fingers[index];
                    const double value = cJSON_GetArrayItem(positions, (int)index)->valuedouble;
                    const double pos_lo = (candidate.mode == HAND_CALIBRATION) ? 0.0 : (double)finger->min_deg;
                    const double pos_hi = (candidate.mode == HAND_CALIBRATION) ? 180.0 : (double)finger->max_deg;
                    if (finger->available && ((value < pos_lo) || (value > pos_hi)))
                    {
                        in_range = false;
                        break;
                    }
                }
                if (!in_range)
                {
                    error = "OUT_OF_RANGE";
                }
                else
                {
                    const char *first_code = NULL;
                    uint32_t applied = 0U;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        const float target = (float)cJSON_GetArrayItem(positions, (int)index)->valuedouble;
                        applied += apply_target_skip(&candidate, index, target, &first_code);
                    }
                    if (applied == 0U)
                    {
                        error = first_code != NULL ? first_code : "NOT_READY";
                    }
                    else
                    {
                        if (source != NULL && strcmp(source, "camera") == 0)
                        {
                            candidate.camera_ms = now_ms;
                            candidate.camera_lost = false;
                        }
                        *controller = candidate;
                        (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                        has_value = true;
                        acknowledged = true;
                    }
                }
            }
        }
        else if ((strcmp(command, "OPEN") == 0) || (strcmp(command, "CLOSE") == 0))
        {
            const bool is_open = strcmp(command, "OPEN") == 0;
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
            int finger_id = 0;
            const bool valid_selector = (id == NULL) || parse_int_value(id, 0, 5, &finger_id);
            if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (!motion_source_allowed(controller, source))
            {
                error = (source != NULL && strcmp(source, "system") == 0) ? "SOURCE_NOT_ALLOWED" : "WRONG_MODE";
            }
            else if (!valid_selector)
            {
                error = "INVALID_ARGUMENT";
            }
            else if ((finger_id > 0) && !controller->fingers[finger_id - 1].available)
            {
                error = "NOT_READY";
            }
            else
            {
                hand_core_t candidate = *controller;
                const char *first_code = NULL;
                uint32_t applied = 0U;
                const uint32_t start = finger_id > 0 ? (uint32_t)(finger_id - 1) : 0U;
                const uint32_t end = finger_id > 0 ? start + 1U : HAND_FINGERS;
                for (uint32_t index = start; index < end; ++index)
                {
                    const hand_finger_t *finger = &candidate.fingers[index];
                    const float target = is_open ? finger->open_deg : finger->closed_deg;
                    applied += apply_target_skip(&candidate, index, target, &first_code);
                }
                if (applied == 0U)
                {
                    error = first_code != NULL ? first_code : "NOT_READY";
                }
                else
                {
                    if (source != NULL && strcmp(source, "camera") == 0)
                    {
                        candidate.camera_ms = now_ms;
                        candidate.camera_lost = false;
                    }
                    *controller = candidate;
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "LOAD_POSE") == 0)
        {
            const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "name"));
            const hand_pose_t *pose = hand_poses_find(pose_library, name);
            if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (!motion_source_allowed(controller, source))
            {
                error = (source != NULL && strcmp(source, "system") == 0) ? "SOURCE_NOT_ALLOWED" : "WRONG_MODE";
            }
            else if (name == NULL)
            {
                error = "INVALID_ARGUMENT";
            }
            else if (pose == NULL)
            {
                error = "NOT_FOUND";
            }
            else
            {
                hand_core_t candidate = *controller;
                const char *first_code = NULL;
                uint32_t applied = 0U;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    const hand_finger_t *finger = &candidate.fingers[index];
                    const float target = finger->open_deg + pose->fractions[index] *
                        (finger->closed_deg - finger->open_deg);
                    applied += apply_target_skip(&candidate, index, target, &first_code);
                }
                if (applied == 0U)
                {
                    error = first_code != NULL ? first_code : "NOT_READY";
                }
                else
                {
                    if (source != NULL && strcmp(source, "camera") == 0)
                    {
                        candidate.camera_ms = now_ms;
                        candidate.camera_lost = false;
                    }
                    *controller = candidate;
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "PLAY_GESTURE") == 0)
        {
            const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "name"));
            const hand_pose_t *pose = hand_poses_find(pose_library, name);
            const bool gesture_source = (source != NULL) && (strcmp(source, "gesture") == 0);
            if (controller->estop)
            {
                error = "FAULT_ACTIVE";
            }
            else if (!(controller->mode == HAND_GESTURE && (privileged || gesture_source)))
            {
                error = (source != NULL && strcmp(source, "system") == 0) ? "SOURCE_NOT_ALLOWED" : "WRONG_MODE";
            }
            else if (name == NULL)
            {
                error = "INVALID_ARGUMENT";
            }
            else if (pose == NULL)
            {
                error = "NOT_FOUND";
            }
            else
            {
                hand_core_t candidate = *controller;
                const char *first_code = NULL;
                uint32_t applied = 0U;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    const hand_finger_t *finger = &candidate.fingers[index];
                    const float target = finger->open_deg + pose->fractions[index] *
                        (finger->closed_deg - finger->open_deg);
                    applied += apply_target_skip(&candidate, index, target, &first_code);
                }
                if (applied == 0U)
                {
                    error = first_code != NULL ? first_code : "NOT_READY";
                }
                else
                {
                    candidate.gesture_cancel_reason[0] = '\0';
                    candidate.gesture_playing = true;
                    candidate.gesture_start_ms = now_ms;
                    copy_text(candidate.active_gesture, sizeof(candidate.active_gesture), pose->name);
                    *controller = candidate;
                    (void)snprintf(value_json, sizeof(value_json), "%lu", (unsigned long)applied);
                    has_value = true;
                    acknowledged = true;
                }
            }
        }
        else if (strcmp(command, "CALIBRATE") == 0)
        {
            const char *action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "action"));
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
            int finger_id = 0;
            if (!privileged && !((source != NULL) && (strcmp(source, "calibration") == 0)))
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if ((action == NULL) || !parse_int_value(id, 0, 5, &finger_id))
            {
                error = "INVALID_ARGUMENT";
            }
            else if (controller->mode != HAND_CALIBRATION)
            {
                error = "WRONG_MODE";
            }
            else if ((strcmp(action, "set_endpoints") == 0))
            {
                const cJSON *min_it = cJSON_GetObjectItemCaseSensitive(request, "min");
                const cJSON *max_it = cJSON_GetObjectItemCaseSensitive(request, "max");
                const cJSON *open_it = cJSON_GetObjectItemCaseSensitive(request, "open");
                const cJSON *closed_it = cJSON_GetObjectItemCaseSensitive(request, "closed");
                if (min_it == NULL) min_it = cJSON_GetObjectItemCaseSensitive(request, "min_angle");
                if (max_it == NULL) max_it = cJSON_GetObjectItemCaseSensitive(request, "max_angle");
                if (open_it == NULL) open_it = cJSON_GetObjectItemCaseSensitive(request, "open_angle");
                if (closed_it == NULL) closed_it = cJSON_GetObjectItemCaseSensitive(request, "closed_angle");
                double lo = 0.0, hi = 0.0, op = 0.0, cl = 0.0;
                if (!parse_number_value(min_it, &lo) || !parse_number_value(max_it, &hi) ||
                    !parse_number_value(open_it, &op) || !parse_number_value(closed_it, &cl))
                {
                    error = "INVALID_ARGUMENT";
                }
                else if ((lo < 0.0) || (hi > 180.0) || (lo >= hi) ||
                         (op < lo) || (op > hi) || (cl < lo) || (cl > hi) ||
                         (fabs(op - cl) < 1.0))
                {
                    error = "LIMIT_VIOLATION";
                }
                else
                {
                    const uint32_t start = (finger_id == 0) ? 0U : (uint32_t)(finger_id - 1);
                    const uint32_t end = (finger_id == 0) ? HAND_FINGERS : (start + 1U);
                    for (uint32_t idx = start; idx < end; ++idx)
                    {
                        hand_finger_t *f = &controller->fingers[idx];
                        f->min_deg = (float)lo;
                        f->max_deg = (float)hi;
                        f->open_deg = (float)op;
                        f->closed_deg = (float)cl;
                        f->open_calibrated = true;
                        f->closed_calibrated = true;
                        if (f->commanded_deg < f->min_deg) f->commanded_deg = f->min_deg;
                        if (f->commanded_deg > f->max_deg) f->commanded_deg = f->max_deg;
                        f->target_deg = f->commanded_deg;
                        f->trajectory.position_deg = f->commanded_deg;
                        f->trajectory.target_deg = f->commanded_deg;
                        f->trajectory.velocity_deg_s = 0.0F;
                        f->trajectory.acceleration_deg_s2 = 0.0F;
                        f->trajectory.moving = false;
                        f->moving = false;
                    }
                    if (cal_save_hook != NULL)
                    {
                        cal_save_hook(controller);
                    }
                    acknowledged = true;
                }
            }
            else if ((finger_id > 0) && !controller->fingers[finger_id - 1].available)
            {
                error = "NOT_READY";
            }
            else
            {
                const uint32_t start = (finger_id == 0) ? 0U : (uint32_t)(finger_id - 1);
                const uint32_t end = (finger_id == 0) ? HAND_FINGERS : (start + 1U);
                if ((strcmp(action, "set_open") == 0) || (strcmp(action, "set_closed") == 0))
                {
                    const bool is_open = strcmp(action, "set_open") == 0;
                    const cJSON *val_it = cJSON_GetObjectItemCaseSensitive(request, "value");
                    double explicit_val = 0.0;
                    const bool has_val = val_it != NULL;
                    if (has_val && (!parse_number_value(val_it, &explicit_val) || explicit_val < 0.0 || explicit_val > 180.0))
                    {
                        error = "INVALID_ARGUMENT";
                    }
                    else
                    {
                        uint32_t applied = 0U;
                        float last_deg = 0.0F;
                        for (uint32_t idx = start; idx < end; ++idx)
                        {
                            hand_finger_t *finger = &controller->fingers[idx];
                            if ((finger_id == 0) && !finger->available) { continue; }
                            const float v = has_val ? (float)explicit_val : finger->commanded_deg;
                            if (v < finger->min_deg) finger->min_deg = v;
                            if (v > finger->max_deg) finger->max_deg = v;
                            if (is_open)
                            {
                                finger->open_deg = v;
                                finger->open_calibrated = true;
                            }
                            else
                            {
                                finger->closed_deg = v;
                                finger->closed_calibrated = true;
                            }
                            last_deg = v;
                            ++applied;
                        }
                        if (applied == 0U)
                        {
                            error = "NOT_READY";
                        }
                        else
                        {
                            if (cal_save_hook != NULL)
                            {
                                cal_save_hook(controller);
                            }
                            (void)snprintf(value_json, sizeof(value_json), "%.4f", (double)last_deg);
                            has_value = true;
                            acknowledged = true;
                        }
                    }
                }
                else if (strcmp(action, "set_limits") == 0)
                {
                    const cJSON *minimum = cJSON_GetObjectItemCaseSensitive(request, "min");
                    const cJSON *maximum = cJSON_GetObjectItemCaseSensitive(request, "max");
                    if (minimum == NULL) minimum = cJSON_GetObjectItemCaseSensitive(request, "min_angle");
                    if (maximum == NULL) maximum = cJSON_GetObjectItemCaseSensitive(request, "max_angle");
                    double lo = 0.0;
                    double hi = 0.0;
                    if (!parse_number_value(minimum, &lo) || !parse_number_value(maximum, &hi))
                    {
                        error = "INVALID_ARGUMENT";
                    }
                    else if ((lo < 0.0) || (hi > 180.0) || (lo >= hi))
                    {
                        error = "LIMIT_VIOLATION";
                    }
                    else
                    {
                        for (uint32_t idx = start; idx < end; ++idx)
                        {
                            hand_finger_t *finger = &controller->fingers[idx];
                            finger->min_deg = (float)lo;
                            finger->max_deg = (float)hi;
                            if (finger->open_deg < finger->min_deg) finger->open_deg = finger->min_deg;
                            if (finger->open_deg > finger->max_deg) finger->open_deg = finger->max_deg;
                            if (finger->closed_deg < finger->min_deg) finger->closed_deg = finger->min_deg;
                            if (finger->closed_deg > finger->max_deg) finger->closed_deg = finger->max_deg;
                            if (finger->commanded_deg < finger->min_deg) finger->commanded_deg = finger->min_deg;
                            if (finger->commanded_deg > finger->max_deg) finger->commanded_deg = finger->max_deg;
                            finger->target_deg = finger->commanded_deg;
                            finger->trajectory.position_deg = finger->commanded_deg;
                            finger->trajectory.target_deg = finger->commanded_deg;
                        }
                        if (cal_save_hook != NULL)
                        {
                            cal_save_hook(controller);
                        }
                        acknowledged = true;
                    }
                }
                else if (strcmp(action, "set_current_baseline") == 0)
                {
                    uint32_t applied = 0U;
                    float last_base = 0.0F;
                    for (uint32_t idx = start; idx < end; ++idx)
                    {
                        hand_finger_t *finger = &controller->fingers[idx];
                        if ((finger_id == 0) && !finger->available) { continue; }
                        if (finger->moving) { error = "BUSY"; continue; }
                        if (!finger->current_valid) { error = "NOT_READY"; continue; }
                        finger->baseline_a = finger->current_a;
                        finger->movement_a = finger->current_a;
                        finger->peak_a = finger->current_a;
                        finger->contact = false;
                        finger->baseline_calibrated = true;
                        last_base = finger->baseline_a;
                        ++applied;
                    }
                    if (applied > 0U)
                    {
                        (void)snprintf(value_json, sizeof(value_json), "%.6f", (double)last_base);
                        has_value = true;
                        acknowledged = true;
                    }
                }
                else if ((finger_id > 0) && (strcmp(action, "set_force_calibration") == 0))
                {
                    hand_finger_t *finger = &controller->fingers[finger_id - 1];
                    const cJSON *slope_item = cJSON_GetObjectItemCaseSensitive(request, "n_per_a");
                    if (slope_item == NULL) slope_item = cJSON_GetObjectItemCaseSensitive(request, "slope");
                    const cJSON *offset_item = cJSON_GetObjectItemCaseSensitive(request, "offset_n");
                    double slope = 0.0;
                    double offset = 0.0;
                    if (!parse_number_value(slope_item, &slope) || !parse_number_value(offset_item, &offset))
                    {
                        error = "INVALID_ARGUMENT";
                    }
                    else if ((slope <= 0.0) || (slope > 1000000.0) || (fabs(offset) > 1000000.0))
                    {
                        error = "OUT_OF_RANGE";
                    }
                    else
                    {
                        finger->force_n_per_a = (float)slope;
                        finger->force_offset_n = (float)offset;
                        finger->force_calibrated = true;
                        (void)snprintf(value_json, sizeof(value_json), "%.4f", slope);
                        has_value = true;
                        acknowledged = true;
                    }
                }
                else if ((finger_id > 0) && (strcmp(action, "clear_force_calibration") == 0))
                {
                    hand_finger_t *finger = &controller->fingers[finger_id - 1];
                    finger->force_calibrated = false;
                    finger->force_n_per_a = 0.0F;
                    finger->force_offset_n = 0.0F;
                    acknowledged = true;
                }
                else
                {
                    error = "INVALID_ARGUMENT";
                }
            }
        }
        else if ((strcmp(command, "SAVE_POSE") == 0) || (strcmp(command, "DELETE_POSE") == 0))
        {
            const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "name"));
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else if (name == NULL)
            {
                error = "INVALID_ARGUMENT";
            }
            else if (strcmp(command, "DELETE_POSE") == 0)
            {
                const hand_pose_t *pose = hand_poses_find(pose_library, name);
                if (pose == NULL)
                {
                    error = "NOT_FOUND";
                }
                else if ((uint32_t)(pose - pose_library) < 6U)
                {
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    acknowledged = hand_poses_delete(pose_library, name);
                    if (!acknowledged)
                    {
                        error = "NOT_FOUND";
                    }
                }
            }
            else
            {
                float fractions[HAND_FINGERS];
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    const hand_finger_t *finger = &controller->fingers[index];
                    fractions[index] = 0.0F;
                    if (!finger->available)
                    {
                        continue;
                    }
                    const float span = finger->closed_deg - finger->open_deg;
                    if (fabsf(span) < 0.001F)
                    {
                        continue;
                    }
                    float fraction = (finger->target_deg - finger->open_deg) / span;
                    if (fraction < 0.0F) fraction = 0.0F;
                    if (fraction > 1.0F) fraction = 1.0F;
                    fractions[index] = fraction;
                }
                const uint32_t saved = hand_poses_save(pose_library, name, fractions);
                if (saved == 0U)
                {
                    acknowledged = true;
                }
                else
                {
                    error = saved == 3U ? "STORAGE_FULL" : "INVALID_ARGUMENT";
                }
            }
        }
        else if (strcmp(command, "RESET_FAULT") == 0)
        {
            if (!privileged)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else
            {
                bool failed = false;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    hand_finger_t *finger = &controller->fingers[index];
                    if (!scope[index] || !finger->available || !finger->fault)
                    {
                        continue;
                    }
                    const float warn = hand_defaults[index].warn_a * hand_grip_current_scale(finger->grip);
                    if (!finger->current_valid || (finger->current_a > warn))
                    {
                        failed = true;
                        continue;
                    }
                    finger->fault = false;
                    finger->overcurrent_pending = false;
                    finger->contact = false;
                    finger->contact_pending = false;
                    finger->warning = false;
                    finger->enabled = false;
                    finger->moving = false;
                    finger->target_deg = finger->commanded_deg;
                }
                if (failed)
                {
                    error = "FAULT_ACTIVE";
                }
                else
                {
                    acknowledged = true;
                }
            }
        }
        else if ((strcmp(command, "STOP") == 0) || (strcmp(command, "DISABLE") == 0) ||
                 (strcmp(command, "RELAX") == 0))
        {
            const bool is_stop = strcmp(command, "STOP") == 0;
            const bool is_relax = strcmp(command, "RELAX") == 0;
            const bool camera_stop_allowed = is_stop && (source != NULL) &&
                (strcmp(source, "camera") == 0) && (controller->mode == HAND_CAMERA);
            if (!privileged && !camera_stop_allowed)
            {
                error = "SOURCE_NOT_ALLOWED";
            }
            else
            {
                if (controller->gesture_playing)
                {
                    copy_text(controller->gesture_cancel_reason,
                        sizeof(controller->gesture_cancel_reason), "stop");
                }
                controller->gesture_playing = false;
                controller->active_gesture[0] = '\0';
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    if (!scope[index])
                    {
                        continue;
                    }
                    hand_finger_t *finger = &controller->fingers[index];
                    finger->moving = false;
                    finger->gesture_speed_deg_s = 0.0F;
                    finger->target_deg = finger->commanded_deg;
                    finger->trajectory.position_deg = finger->commanded_deg;
                    finger->trajectory.target_deg = finger->commanded_deg;
                    finger->trajectory.velocity_deg_s = 0.0F;
                    finger->trajectory.acceleration_deg_s2 = 0.0F;
                    finger->trajectory.moving = false;
                    if (!is_stop)
                    {
                        finger->enabled = false;
                        if (is_relax)
                        {
                            finger->relaxed = true;
                        }
                    }
                }
                if (camera_stop_allowed)
                {
                    controller->camera_ms = now_ms;
                    controller->camera_lost = false;
                }
                acknowledged = true;
            }
        }
    }

    if (acknowledged)
    {
        if (has_value)
        {
            count = snprintf(output, capacity,
                "{\"type\":\"ack\",\"id\":%s,\"ok\":true,\"command\":\"%s\",\"message\":\"ok\","
                "\"mode\":\"%s\",\"value\":%s,\"controller_ready\":true}\n",
                id_json, command_buf, MODE_NAMES[controller->mode], value_json);
        }
        else
        {
            count = snprintf(output, capacity,
                "{\"type\":\"ack\",\"id\":%s,\"ok\":true,\"command\":\"%s\",\"message\":\"ok\","
                "\"mode\":\"%s\",\"controller_ready\":true}\n",
                id_json, command_buf, MODE_NAMES[controller->mode]);
        }
    }
    else
    {
        char command_json[192];
        json_escape(command_buf, command_json, sizeof(command_json));
        count = snprintf(output, capacity,
            "{\"type\":\"error\",\"id\":%s,\"ok\":false,\"command\":\"%s\",\"code\":\"%s\",\"message\":\"%s\"}\n",
            id_json, command_json, error, human_message(error));
    }

finish:
    hand_protocol_poll_events(now_ms);
    cJSON_Delete(request);
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    return (size_t)count;
}
