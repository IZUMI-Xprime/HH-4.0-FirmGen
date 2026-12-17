/* Fixed-arena JSON validation and safe-stage responses; no motion authorization. */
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
static hand_pose_t pose_library[HAND_POSE_CAPACITY];
static bool poses_initialized;
static const char * const mode_names[] = {"SAFE", "MANUAL", "CAMERA", "GESTURE", "DIGITAL_TWIN", "CALIBRATION"};

void hand_protocol_bind(hand_core_t *hand)
{
    controller = hand;
    if (!poses_initialized)
    {
        hand_poses_init(pose_library);
        poses_initialized = true;
    }
}

size_t hand_protocol_telemetry(char *output, size_t capacity, uint32_t now_ms)
{
    if ((controller == NULL) || (output == NULL) || (capacity == 0U) ||
        ((unsigned)controller->mode >= sizeof(mode_names) / sizeof(mode_names[0])))
    {
        return 0U;
    }
    static const int servo_gpios[HAND_FINGERS] = APP_SERVO_GPIOS;
    static const int current_gpios[HAND_FINGERS] = APP_CURRENT_GPIOS;
    static const int input_gpios[HAND_FINGERS] = APP_INPUT_GPIOS;
    int count = snprintf(output, capacity,
        "{\"type\":\"telemetry\",\"protocol\":1,\"firmware\":\"1.0.0\","
        "\"board\":\"PCB Cupid Glyph C6 (GD002)\",\"mcu\":\"Espressif ESP32-C6 (ESP32-C6-MINI-1-N4)\","
        "\"simulated\":false,\"controller_ready\":false,\"timestamp_ms\":%lu,\"mode\":\"%s\","
        "\"estop\":%s,\"camera_link_lost\":%s,\"position_feedback_available\":false,"
        "\"position_feedback_source\":\"none\",\"finger_select_mode\":\"%s\","
        "\"camera_loss_behavior\":\"%s\",\"gesture_playing\":%s,\"active_gesture\":\"%s\","
        "\"estop_reason\":%s,\"configured_fingers\":[true,true,true,true,true],\"fingers\":[",
        (unsigned long)now_ms, mode_names[controller->mode], controller->estop ? "true" : "false",
        controller->camera_lost ? "true" : "false", controller->manual_selection ? "manual" : "auto",
        controller->camera_stop ? "stop" : "hold",
        controller->gesture_playing ? "true" : "false", controller->active_gesture,
        controller->estop ? "\"operator\"" : "null");
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    size_t used = (size_t)count;
    static const char * const names[HAND_FINGERS] = {"Thumb", "Index", "Middle", "Ring", "Little"};
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        const hand_finger_t *finger = &controller->fingers[index];
        char current_json[32] = "null";
        if (finger->current_valid)
        {
            const int formatted = snprintf(current_json, sizeof(current_json), "%.6f", (double)finger->current_a);
            if ((formatted < 0) || ((size_t)formatted >= sizeof(current_json)))
            {
                return 0U;
            }
        }
        count = snprintf(output + used, capacity - used,
            "%s{\"id\":%u,\"name\":\"%s\",\"configured\":true,\"attached\":%s,\"selected\":%s,"
            "\"available\":%s,\"enabled\":%s,\"relaxed\":%s,\"fault\":%s,\"fault_code\":\"%s\","
            "\"calibrated\":%s,\"calibration_status\":\"%s\",\"moving\":%s,"
            "\"position_feedback\":\"open_loop_trajectory\",\"estimated_position\":%.3f,"
            "\"commanded_position\":%.3f,\"target_position\":%.3f,\"current\":%s,"
            "\"limit_switch\":%s,\"limit_triggered\":%s,\"limit_direction\":%d,"
            "\"contact_detected\":%s,\"overcurrent_warning\":%s,\"estimated_force_n\":null,"
            "\"force_calibrated\":%s,\"min_angle\":%.3f,\"max_angle\":%.3f,"
            "\"open_angle\":%.3f,\"closed_angle\":%.3f,\"speed_limit\":%.3f,"
            "\"open_calibrated\":%s,\"closed_calibrated\":%s,\"baseline_calibrated\":%s,"
            "\"servo_gpio\":%d,\"current_gpio\":%d,\"input_gpio\":%d}",
            index == 0U ? "" : ",", (unsigned)(index + 1U), names[index],
            finger->attached ? "true" : "false", finger->selected ? "true" : "false",
            finger->available ? "true" : "false", finger->enabled ? "true" : "false",
            finger->relaxed ? "true" : "false", finger->available && finger->fault ? "true" : "false",
            !finger->available ? "NONE" : (finger->fault ? "CURRENT_FAULT" : "NONE"),
            finger->open_calibrated && finger->closed_calibrated && finger->baseline_calibrated ? "true" : "false",
            !finger->available ? "detached" :
                (finger->open_calibrated && finger->closed_calibrated && finger->baseline_calibrated ? "calibrated" : "not_calibrated"), finger->moving ? "true" : "false",
            (double)finger->commanded_deg, (double)finger->commanded_deg, (double)finger->target_deg,
            current_json, finger->input_low ? "true" : "false", finger->limit ? "true" : "false",
            (int)finger->limit_direction, finger->contact ? "true" : "false", finger->warning ? "true" : "false",
            finger->force_calibrated ? "true" : "false", (double)finger->min_deg, (double)finger->max_deg,
            (double)finger->open_deg, (double)finger->closed_deg, (double)finger->speed_deg_s,
            finger->open_calibrated ? "true" : "false", finger->closed_calibrated ? "true" : "false",
            finger->baseline_calibrated ? "true" : "false",
            servo_gpios[index], current_gpios[index], input_gpios[index]);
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
    count = snprintf(output + used, capacity - used,
        "],\"inputs\":[%s,%s,%s,%s,%s],\"attached_fingers\":[%s,%s,%s,%s,%s]}\n",
        controller->fingers[0].input_low ? "true" : "false",
        controller->fingers[1].input_low ? "true" : "false",
        controller->fingers[2].input_low ? "true" : "false",
        controller->fingers[3].input_low ? "true" : "false",
        controller->fingers[4].input_low ? "true" : "false",
        controller->fingers[0].attached ? "true" : "false",
        controller->fingers[1].attached ? "true" : "false",
        controller->fingers[2].attached ? "true" : "false",
        controller->fingers[3].attached ? "true" : "false",
        controller->fingers[4].attached ? "true" : "false");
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

/* Preserve the exact JSON token for top-level id, including large integers.
 * Called only after full JSON validation. Reject duplicate IDs as ambiguous.
 */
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

/* Individual objects borrow the request arena; reclaimed together next request. */
static void hand_protocol_release(void *pointer)
{
    (void)pointer;
}

size_t hand_protocol_reply(const char *line, char *output, size_t capacity, uint32_t now_ms)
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
    /* Bound parser recursion before invoking cJSON on externally supplied input. */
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
    const char *command = NULL;
    if (cJSON_IsObject(request))
    {
        if (!hand_protocol_copy_id(line, length, id_json, sizeof(id_json)))
        {
            cJSON_Delete(request);
            const int rejected = snprintf(output, capacity,
                "{\"type\":\"error\",\"id\":null,\"ok\":false,\"code\":\"INVALID_ARGUMENT\"}\n");
            return ((rejected > 0) && ((size_t)rejected < capacity)) ? (size_t)rejected : 0U;
        }
        cJSON *item = cJSON_GetObjectItemCaseSensitive(request, "command");
        command = cJSON_GetStringValue(item);
        error = command == NULL ? "INVALID_COMMAND" : "NOT_READY";
    }
    if (command != NULL)
    {
        const cJSON *source_item = cJSON_GetObjectItemCaseSensitive(request, "source");
        if (source_item != NULL)
        {
            const char *source = cJSON_GetStringValue(source_item);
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
    int count;
    if ((command != NULL) && (strcmp(command, "PING") == 0))
    {
        count = snprintf(output, capacity,
            "{\"type\":\"pong\",\"id\":%s,\"ok\":true,\"firmware\":\"1.0.0\",\"timestamp_ms\":%lu}\n",
            id_json, (unsigned long)now_ms);
    }
    else if ((command != NULL) && (controller != NULL) && (strcmp(command, "GET_CONFIG") == 0))
    {
        count = snprintf(output, capacity,
            "{\"type\":\"config\",\"id\":%s,\"controller_ready\":false,"
            "\"adc\":{\"unit\":1,\"bits\":12,\"attenuation_db\":6,\"full_scale_mv\":1900,\"shunt_ohm\":0.56583124},"
            "\"wiring\":{\"led_gpio\":%d,\"i2c_available\":false},"
            "\"finger_select_mode\":\"%s\",\"attached_fingers\":[%s,%s,%s,%s,%s],\"fingers\":[",
            id_json, APP_LED_GPIO, controller->manual_selection ? "manual" : "auto",
            controller->fingers[0].attached ? "true" : "false",
            controller->fingers[1].attached ? "true" : "false",
            controller->fingers[2].attached ? "true" : "false",
            controller->fingers[3].attached ? "true" : "false",
            controller->fingers[4].attached ? "true" : "false");
        size_t used = ((count >= 0) && ((size_t)count < capacity)) ? (size_t)count : capacity;
        for (uint32_t index = 0U; (index < HAND_FINGERS) && (used < capacity); ++index)
        {
            const hand_finger_t *finger = &controller->fingers[index];
            count = snprintf(output + used, capacity - used,
                "%s{\"id\":%u,\"min_angle\":%.3f,\"max_angle\":%.3f,\"open_angle\":%.3f,\"closed_angle\":%.3f,"
                "\"speed_limit\":%.3f,\"max_current\":%.3f}",
                index == 0U ? "" : ",", (unsigned)(index + 1U), (double)finger->min_deg,
                (double)finger->max_deg, (double)finger->open_deg, (double)finger->closed_deg,
                (double)finger->speed_deg_s, (double)hand_defaults[index].max_a);
            if ((count < 0) || ((size_t)count >= capacity - used))
            {
                used = capacity;
                break;
            }
            used += (size_t)count;
        }
        if ((used >= capacity) || (capacity - used < 4U))
        {
            cJSON_Delete(request);
            return 0U;
        }
        memcpy(output + used, "]}\n", 4U);
        cJSON_Delete(request);
        return used + 3U;
    }
    else if ((command != NULL) && (strcmp(command, "LIST_GESTURES") == 0))
    {
        count = snprintf(output, capacity, "{\"type\":\"gestures\",\"id\":%s,\"gestures\":[", id_json);
        size_t used = ((count >= 0) && ((size_t)count < capacity)) ? (size_t)count : capacity;
        bool first = true;
        for (uint32_t index = 0U; (index < HAND_POSE_CAPACITY) && (used < capacity); ++index)
        {
            if (!pose_library[index].occupied)
            {
                continue;
            }
            const hand_pose_t *pose = &pose_library[index];
            count = snprintf(output + used, capacity - used,
                "%s{\"name\":\"%s\",\"fractions\":[%.4f,%.4f,%.4f,%.4f,%.4f],\"builtin\":%s}",
                first ? "" : ",", pose->name, (double)pose->fractions[0], (double)pose->fractions[1],
                (double)pose->fractions[2], (double)pose->fractions[3], (double)pose->fractions[4],
                index < 6U ? "true" : "false");
            if ((count < 0) || ((size_t)count >= capacity - used))
            {
                used = capacity;
                break;
            }
            used += (size_t)count;
            first = false;
        }
        if ((used >= capacity) || (capacity - used < 4U))
        {
            cJSON_Delete(request);
            return 0U;
        }
        memcpy(output + used, "]}\n", 4U);
        cJSON_Delete(request);
        return used + 3U;
    }
    else if ((command != NULL) && (strcmp(command, "HELLO") == 0))
    {
        count = snprintf(output, capacity,
            "{\"type\":\"ack\",\"id\":%s,\"ok\":true,\"protocol\":1,\"firmware\":\"1.0.0\","
            "\"board\":\"PCB Cupid Glyph C6 (GD002)\",\"mcu\":\"Espressif ESP32-C6 (ESP32-C6-MINI-1-N4)\","
            "\"simulated\":false,\"fingers\":5,\"telemetry_period_ms\":100,\"controller_ready\":false}\n", id_json);
    }
    else
    {
        bool acknowledged = false;
        if ((command != NULL) && (controller != NULL))
        {
            const char *source = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "source"));
            const bool source_missing = !cJSON_HasObjectItem(request, "source");
            const bool privileged = source_missing || ((source != NULL) &&
                ((strcmp(source, "manual") == 0) || (strcmp(source, "system") == 0)));
            if ((strcmp(command, "ESTOP") == 0) || (strcmp(command, "EMERGENCY_STOP") == 0))
            {
                hand_core_estop(controller);
                acknowledged = true;
            }
            else if ((strcmp(command, "CALIBRATE") == 0) || (strcmp(command, "SET_SPEED") == 0))
            {
                const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
                if (!privileged && ((source == NULL) || (strcmp(source, "calibration") != 0)))
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else if (!cJSON_IsNumber(id) || !isfinite(id->valuedouble) ||
                         (id->valuedouble < 1.0) || (id->valuedouble > 5.0) ||
                         (floor(id->valuedouble) != id->valuedouble))
                {
                    error = "UNKNOWN_FINGER";
                }
                else
                {
                    const uint32_t index = (uint32_t)id->valuedouble - 1U;
                    hand_finger_t *finger = &controller->fingers[index];
                    const cJSON *value = cJSON_GetObjectItemCaseSensitive(request, "value");
                    const bool numeric = cJSON_IsNumber(value) && isfinite(value->valuedouble);
                    const char *action = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "action"));
                    if (strcmp(command, "SET_SPEED") == 0)
                    {
                        if (numeric && (value->valuedouble > 0.0) &&
                            (value->valuedouble <= (double)hand_defaults[index].max_speed_deg_s))
                        {
                            finger->speed_deg_s = (float)value->valuedouble;
                            acknowledged = true;
                        }
                        else
                        {
                            error = "OUT_OF_RANGE";
                        }
                    }
                    else if (controller->mode != HAND_CALIBRATION)
                    {
                        error = "WRONG_MODE";
                    }
                    else if (finger->moving)
                    {
                        error = "BUSY";
                    }
                    else if (action == NULL)
                    {
                        error = "INVALID_ARGUMENT";
                    }
                    else if ((strcmp(action, "set_open") == 0) || (strcmp(action, "set_closed") == 0))
                    {
                        if (!numeric || (value->valuedouble < finger->min_deg) || (value->valuedouble > finger->max_deg))
                        {
                            error = "OUT_OF_RANGE";
                        }
                        else if (strcmp(action, "set_open") == 0)
                        {
                            finger->open_deg = (float)value->valuedouble;
                            finger->open_calibrated = true;
                            acknowledged = true;
                        }
                        else
                        {
                            finger->closed_deg = (float)value->valuedouble;
                            finger->closed_calibrated = true;
                            acknowledged = true;
                        }
                    }
                    else if (strcmp(action, "set_limits") == 0)
                    {
                        const cJSON *minimum = cJSON_GetObjectItemCaseSensitive(request, "min_angle");
                        const cJSON *maximum = cJSON_GetObjectItemCaseSensitive(request, "max_angle");
                        if (!cJSON_IsNumber(minimum) || !cJSON_IsNumber(maximum) ||
                            !isfinite(minimum->valuedouble) || !isfinite(maximum->valuedouble) ||
                            (minimum->valuedouble < 0.0) || (maximum->valuedouble > 180.0) ||
                            (minimum->valuedouble >= maximum->valuedouble) ||
                            (finger->commanded_deg < minimum->valuedouble) ||
                            (finger->commanded_deg > maximum->valuedouble) ||
                            (finger->open_deg < minimum->valuedouble) ||
                            (finger->open_deg > maximum->valuedouble) ||
                            (finger->closed_deg < minimum->valuedouble) ||
                            (finger->closed_deg > maximum->valuedouble))
                        {
                            error = "OUT_OF_RANGE";
                        }
                        else
                        {
                            finger->min_deg = (float)minimum->valuedouble;
                            finger->max_deg = (float)maximum->valuedouble;
                            acknowledged = true;
                        }
                    }
                    else if (strcmp(action, "set_current_baseline") == 0)
                    {
                        if (!finger->current_valid)
                        {
                            error = "NOT_READY";
                        }
                        else
                        {
                            finger->baseline_a = finger->current_a;
                            finger->baseline_calibrated = true;
                            acknowledged = true;
                        }
                    }
                    else if (strcmp(action, "clear_force_calibration") == 0)
                    {
                        finger->force_calibrated = false;
                        finger->force_n_per_a = 0.0F;
                        acknowledged = true;
                    }
                    else if (strcmp(action, "set_force_calibration") == 0)
                    {
                        if (!numeric || (value->valuedouble <= 0.0) || (value->valuedouble > 1000000.0))
                        {
                            error = "OUT_OF_RANGE";
                        }
                        else
                        {
                            finger->force_n_per_a = (float)value->valuedouble;
                            finger->force_calibrated = true;
                            acknowledged = true;
                        }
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
                else if (strcmp(command, "DELETE_POSE") == 0)
                {
                    acknowledged = hand_poses_delete(pose_library, name);
                    error = "NOT_FOUND";
                }
                else
                {
                    float fractions[HAND_FINGERS];
                    bool valid = true;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        const hand_finger_t *finger = &controller->fingers[index];
                        const float span = finger->closed_deg - finger->open_deg;
                        if (fabsf(span) < 0.001F)
                        {
                            valid = false;
                            break;
                        }
                        fractions[index] = (finger->commanded_deg - finger->open_deg) / span;
                        valid = valid && isfinite(fractions[index]) &&
                            (fractions[index] >= 0.0F) && (fractions[index] <= 1.0F);
                    }
                    const uint32_t saved = valid ? hand_poses_save(pose_library, name, fractions) : 1U;
                    acknowledged = saved == 0U;
                    error = saved == 3U ? "STORAGE_FULL" : "INVALID_ARGUMENT";
                }
            }
            else if ((strcmp(command, "GET_STATUS") == 0) || (strcmp(command, "GET_CURRENT") == 0))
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
                else if ((behavior != NULL) && ((strcmp(behavior, "hold") == 0) ||
                         (strcmp(behavior, "stop") == 0)))
                {
                    controller->camera_stop = strcmp(behavior, "stop") == 0;
                    acknowledged = true;
                }
                else
                {
                    error = "INVALID_ARGUMENT";
                }
            }
            else if (strcmp(command, "SET_GRIP_PROFILE") == 0)
            {
                const char *profile = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "profile"));
                if (!privileged)
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else if (profile == NULL)
                {
                    error = "INVALID_ARGUMENT";
                }
                else if (strcmp(profile, "gentle") == 0)
                {
                    controller->speed_scale = 0.50F;
                    controller->current_scale = 0.60F;
                    acknowledged = true;
                }
                else if (strcmp(profile, "normal") == 0)
                {
                    controller->speed_scale = 0.80F;
                    controller->current_scale = 0.80F;
                    acknowledged = true;
                }
                else if (strcmp(profile, "firm") == 0)
                {
                    controller->speed_scale = 1.0F;
                    controller->current_scale = 0.95F;
                    acknowledged = true;
                }
                else
                {
                    error = "INVALID_ARGUMENT";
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
                         (strcmp(profile, "trapezoid") != 0)))
                {
                    /* Do not advertise the provisional discrete scurve as validated. */
                    error = "INVALID_ARGUMENT";
                }
                else
                {
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        controller->fingers[index].profile = strcmp(profile, "linear") == 0 ?
                            HAND_LINEAR : HAND_TRAPEZOID;
                    }
                    acknowledged = true;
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
                    bool ready = true;
                    bool any = false;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        const hand_finger_t *finger = &controller->fingers[index];
                        any = any || finger->available;
                        ready = ready && (!finger->available ||
                            (finger->input_valid && finger->current_valid && !finger->fault));
                    }
                    if (!ready || !any)
                    {
                        error = "NOT_READY";
                    }
                    else
                    {
                        for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                        {
                            hand_finger_t *finger = &controller->fingers[index];
                            if (finger->available)
                            {
                                finger->enabled = true;
                                finger->relaxed = false;
                            }
                        }
                        acknowledged = true;
                    }
                }
            }
            else if ((strcmp(command, "SET_POSITION") == 0) || (strcmp(command, "JOG") == 0) ||
                     (strcmp(command, "SET_POSITIONS") == 0) ||
                     (strcmp(command, "OPEN") == 0) || (strcmp(command, "CLOSE") == 0) ||
                     (strcmp(command, "LOAD_POSE") == 0))
            {
                const bool camera = (source != NULL) && (strcmp(source, "camera") == 0);
                const bool twin_source = (source != NULL) && (strcmp(source, "twin") == 0);
                const bool calibration_source = (source != NULL) && (strcmp(source, "calibration") == 0);
                const bool allowed = (privileged && (controller->mode == HAND_MANUAL)) ||
                                     (camera && (controller->mode == HAND_CAMERA)) ||
                                     ((privileged || twin_source) && (controller->mode == HAND_TWIN)) ||
                                     ((privileged || calibration_source) && (controller->mode == HAND_CALIBRATION));
                if (!allowed)
                {
                    error = "WRONG_MODE";
                }
                else
                {
                    hand_core_t candidate = *controller;
                    hand_result_t result = HAND_INVALID;
                    if (strcmp(command, "LOAD_POSE") == 0)
                    {
                        const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "name"));
                        const hand_pose_t *pose = hand_poses_find(pose_library, name);
                        if (pose != NULL)
                        {
                            result = HAND_OK;
                            for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                            {
                                if (candidate.fingers[index].available)
                                {
                                    const float target = candidate.fingers[index].open_deg + pose->fractions[index] *
                                        (candidate.fingers[index].closed_deg - candidate.fingers[index].open_deg);
                                    result = hand_core_target(&candidate, index, target);
                                    if (result != HAND_OK)
                                    {
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    else if ((strcmp(command, "OPEN") == 0) || (strcmp(command, "CLOSE") == 0))
                    {
                        result = HAND_OK;
                        for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                        {
                            if (candidate.fingers[index].available)
                            {
                                const float target = strcmp(command, "OPEN") == 0 ?
                                    candidate.fingers[index].open_deg : candidate.fingers[index].closed_deg;
                                result = hand_core_target(&candidate, index, target);
                                if (result != HAND_OK)
                                {
                                    break;
                                }
                            }
                        }
                    }
                    else if (strcmp(command, "SET_POSITIONS") == 0)
                    {
                        const cJSON *positions = cJSON_GetObjectItemCaseSensitive(request, "positions");
                        if (cJSON_IsArray(positions) && (cJSON_GetArraySize(positions) == (int)HAND_FINGERS))
                        {
                            result = HAND_OK;
                            for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                            {
                                const cJSON *angle = cJSON_GetArrayItem(positions, (int)index);
                                if (!cJSON_IsNumber(angle) || !isfinite(angle->valuedouble) ||
                                    (angle->valuedouble < 0.0) || (angle->valuedouble > 180.0))
                                {
                                    result = HAND_INVALID;
                                    break;
                                }
                                if (candidate.fingers[index].available)
                                {
                                    result = hand_core_target(&candidate, index, (float)angle->valuedouble);
                                    if (result != HAND_OK)
                                    {
                                        break;
                                    }
                                }
                            }
                        }
                    }
                    else
                    {
                        const cJSON *id = cJSON_GetObjectItemCaseSensitive(request, "finger");
                        const bool jog = strcmp(command, "JOG") == 0;
                        const cJSON *angle = cJSON_GetObjectItemCaseSensitive(request, jog ? "delta" : "position");
                        if (cJSON_IsNumber(id) && (id->valuedouble >= 1.0) && (id->valuedouble <= 5.0) &&
                            (floor(id->valuedouble) == id->valuedouble) && cJSON_IsNumber(angle) &&
                            isfinite(angle->valuedouble) && (angle->valuedouble >= -180.0) && (angle->valuedouble <= 180.0))
                        {
                            const uint32_t index = (uint32_t)id->valuedouble - 1U;
                            const float target = (float)angle->valuedouble + (jog ? candidate.fingers[index].commanded_deg : 0.0F);
                            result = hand_core_target(&candidate, index, target);
                        }
                    }
                    static const char * const errors[] = {
                        "NONE", "INVALID_ARGUMENT", "NOT_READY", "DISABLED", "FAULT_ACTIVE", "LIMIT_VIOLATION", "WRONG_MODE"
                    };
                    if (result == HAND_OK)
                    {
                        if (camera)
                        {
                            candidate.camera_ms = now_ms;
                            candidate.camera_lost = false;
                        }
                        *controller = candidate;
                        acknowledged = true;
                    }
                    else
                    {
                        error = errors[result];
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
                    bool clearable = true;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        const hand_finger_t *finger = &controller->fingers[index];
                        if (finger->available && (!finger->current_valid ||
                            (finger->current_a > hand_defaults[index].warn_a * controller->current_scale)))
                        {
                            clearable = false;
                        }
                    }
                    if (!clearable)
                    {
                        error = "FAULT_ACTIVE";
                    }
                    else
                    {
                        for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                        {
                            if (controller->fingers[index].available)
                            {
                                controller->fingers[index].fault = false;
                                controller->fingers[index].overcurrent_pending = false;
                            }
                        }
                        acknowledged = true;
                    }
                }
            }
            else if (strcmp(command, "PLAY_GESTURE") == 0)
            {
                const char *name = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "name"));
                const hand_pose_t *pose = hand_poses_find(pose_library, name);
                if (!privileged)
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else if (controller->mode != HAND_GESTURE)
                {
                    error = "WRONG_MODE";
                }
                else if (pose == NULL)
                {
                    error = "NOT_FOUND";
                }
                else
                {
                    hand_core_t candidate = *controller;
                    hand_result_t result = HAND_OK;
                    bool any = false;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        hand_finger_t *finger = &candidate.fingers[index];
                        if (finger->available)
                        {
                            any = true;
                            const float target = finger->open_deg + pose->fractions[index] *
                                (finger->closed_deg - finger->open_deg);
                            result = hand_core_target(&candidate, index, target);
                            if (result != HAND_OK)
                            {
                                break;
                            }
                        }
                    }
                    if ((result != HAND_OK) || !any)
                    {
                        error = result == HAND_LIMIT ? "LIMIT_VIOLATION" : "NOT_READY";
                    }
                    else
                    {
                        candidate.gesture_playing = true;
                        candidate.gesture_start_ms = now_ms;
                        memcpy(candidate.active_gesture, pose->name, strlen(pose->name) + 1U);
                        *controller = candidate;
                        acknowledged = true;
                    }
                }
            }
            else if (strcmp(command, "SET_MODE") == 0)
            {
                const char *mode = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(request, "mode"));
                if (!privileged)
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else if ((mode == NULL) || ((strcmp(mode, "SAFE") != 0) &&
                         (strcmp(mode, "MANUAL") != 0) && (strcmp(mode, "CAMERA") != 0) &&
                         (strcmp(mode, "CALIBRATION") != 0) && (strcmp(mode, "GESTURE") != 0) &&
                         (strcmp(mode, "DIGITAL_TWIN") != 0)))
                {
                    error = "INVALID_ARGUMENT";
                }
                else if (controller->estop && (strcmp(mode, "SAFE") != 0))
                {
                    error = "FAULT_ACTIVE";
                }
                else
                {
                    controller->mode = strcmp(mode, "MANUAL") == 0 ? HAND_MANUAL :
                        (strcmp(mode, "CAMERA") == 0 ? HAND_CAMERA :
                        (strcmp(mode, "CALIBRATION") == 0 ? HAND_CALIBRATION :
                        (strcmp(mode, "GESTURE") == 0 ? HAND_GESTURE :
                        (strcmp(mode, "DIGITAL_TWIN") == 0 ? HAND_TWIN : HAND_SAFE))));
                    controller->camera_lost = false;
                    controller->gesture_playing = false;
                    controller->active_gesture[0] = '\0';
                    controller->camera_ms = now_ms;
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        hand_finger_t *finger = &controller->fingers[index];
                        finger->enabled = false;
                        finger->relaxed = true;
                        finger->moving = false;
                        finger->target_deg = finger->commanded_deg;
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
                        for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                        {
                            hand_finger_t *finger = &controller->fingers[index];
                            finger->attached = finger->input_low;
                            finger->left_home = !finger->input_low;
                            finger->limit = false;
                            finger->limit_direction = 0;
                        }
                        acknowledged = true;
                    }
                }
                if (acknowledged)
                {
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        hand_finger_t *finger = &controller->fingers[index];
                        finger->available = controller->manual_selection ? finger->selected : finger->attached;
                        if (!finger->available)
                        {
                            finger->enabled = false;
                            finger->relaxed = true;
                            finger->moving = false;
                            finger->target_deg = finger->commanded_deg;
                        }
                    }
                }
            }
            else if (strcmp(command, "CLEAR_ESTOP") == 0)
            {
                bool has_fault = false;
                for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                {
                    has_fault = has_fault || controller->fingers[index].fault;
                }
                if (!privileged)
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else if (has_fault)
                {
                    error = "FAULT_ACTIVE";
                }
                else
                {
                    controller->estop = false;
                    acknowledged = true;
                }
            }
            else if ((strcmp(command, "STOP") == 0) || (strcmp(command, "DISABLE") == 0) ||
                     (strcmp(command, "RELAX") == 0))
            {
                if (!privileged)
                {
                    error = "SOURCE_NOT_ALLOWED";
                }
                else
                {
                    controller->gesture_playing = false;
                    controller->active_gesture[0] = '\0';
                    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
                    {
                        hand_finger_t *finger = &controller->fingers[index];
                        finger->moving = false;
                        finger->enabled = false;
                        finger->target_deg = finger->commanded_deg;
                        if (strcmp(command, "RELAX") == 0)
                        {
                            finger->relaxed = true;
                        }
                    }
                    acknowledged = true;
                }
            }
        }
        if (acknowledged)
        {
            count = snprintf(output, capacity,
                "{\"type\":\"ack\",\"id\":%s,\"ok\":true,\"mode\":\"%s\",\"controller_ready\":false}\n",
                id_json, mode_names[controller->mode]);
        }
        else
        {
            count = snprintf(output, capacity,
                "{\"type\":\"error\",\"id\":%s,\"ok\":false,\"code\":\"%s\",\"message\":\"Controller integration incomplete; motion unavailable\"}\n",
                id_json, error);
        }
    }
    cJSON_Delete(request);
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    return (size_t)count;
}
