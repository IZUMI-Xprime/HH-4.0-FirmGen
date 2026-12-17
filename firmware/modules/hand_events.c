/* Captures measured controller state edges without heap allocation or hardware I/O. */
#include "hand_events.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* Preserve queued chronological order; overflow is counted rather than overwritten. */
static void hand_events_push(hand_events_t *events, const char *name, uint32_t finger, uint32_t now_ms)
{
    if (events->count == HAND_EVENT_CAPACITY)
    {
        if (events->dropped != UINT32_MAX)
        {
            ++events->dropped;
        }
        return;
    }
    const uint32_t slot = (events->head + events->count) % HAND_EVENT_CAPACITY;
    events->entries[slot] = (hand_event_t){name, finger, now_ms};
    ++events->count;
}

void hand_events_init(hand_events_t *events, const hand_core_t *hand)
{
    if ((events != NULL) && (hand != NULL))
    {
        memset(events, 0, sizeof(*events));
        events->previous = *hand;
    }
}

void hand_events_capture(hand_events_t *events, const hand_core_t *hand, uint32_t now_ms)
{
    if ((events == NULL) || (hand == NULL))
    {
        return;
    }
    const hand_core_t *previous = &events->previous;
    if (hand->estop != previous->estop)
    {
        hand_events_push(events, hand->estop ? "estop" : "estop_cleared", 0U, now_ms);
    }
    if (hand->mode != previous->mode)
    {
        hand_events_push(events, "mode_change", 0U, now_ms);
    }
    if (hand->camera_lost != previous->camera_lost)
    {
        hand_events_push(events, hand->camera_lost ? "camera_link_lost" : "camera_link_restored", 0U, now_ms);
    }
    if (hand->gesture_playing != previous->gesture_playing)
    {
        hand_events_push(events, hand->gesture_playing ? "gesture_started" : "gesture_finished", 0U, now_ms);
    }
    for (uint32_t index = 0U; index < HAND_FINGERS; ++index)
    {
        const hand_finger_t *current = &hand->fingers[index];
        const hand_finger_t *old = &previous->fingers[index];
        const uint32_t id = index + 1U;
        if (current->available != old->available)
        {
            hand_events_push(events, "finger_presence", id, now_ms);
        }
        if (current->available && current->fault && !old->fault)
        {
            hand_events_push(events, "finger_fault", id, now_ms);
        }
        if (current->available && current->warning && !old->warning)
        {
            hand_events_push(events, "finger_warning", id, now_ms);
        }
        if (current->available && (current->contact != old->contact))
        {
            hand_events_push(events, current->contact ? "contact_on" : "contact_off", id, now_ms);
        }
        if (current->limit != old->limit)
        {
            hand_events_push(events, current->limit ? "limit_triggered" : "limit_cleared", id, now_ms);
        }
    }
    events->previous = *hand;
}

size_t hand_events_pop(hand_events_t *events, char *output, size_t capacity)
{
    if ((events == NULL) || (output == NULL) || (capacity == 0U) || (events->count == 0U))
    {
        return 0U;
    }
    const hand_event_t *event = &events->entries[events->head];
    const int count = snprintf(output, capacity,
        "{\"type\":\"event\",\"event\":\"%s\",\"finger\":%u,\"timestamp_ms\":%lu,"
        "\"message\":\"%s\",\"dropped_events\":%lu}\n", event->name, (unsigned)event->finger,
        (unsigned long)event->timestamp_ms, event->name, (unsigned long)events->dropped);
    if ((count < 0) || ((size_t)count >= capacity))
    {
        return 0U;
    }
    events->head = (events->head + 1U) % HAND_EVENT_CAPACITY;
    --events->count;
    return (size_t)count;
}
