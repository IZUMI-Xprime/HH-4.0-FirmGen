/* Single-owner bounded event queue for controller state transitions. */
#ifndef HAND_EVENTS_H
#define HAND_EVENTS_H
#include <stddef.h>
#include <stdint.h>
#include "hand_core.h"
#define HAND_EVENT_CAPACITY (32U)
typedef struct
{
    const char *name;
    uint32_t finger, timestamp_ms;
} hand_event_t;
typedef struct
{
    hand_event_t entries[HAND_EVENT_CAPACITY];
    uint32_t head, count, dropped;
    hand_core_t previous;
} hand_events_t;
/**
 * @brief Starts transition comparison against the supplied current state.
 * @param[out] events Caller-owned queue; NULL ignored.
 * @param[in] hand Borrowed initialized controller; NULL ignored.
 * @note Single-owner, no allocation. Initial conditions do not generate edges.
 */
void hand_events_init(hand_events_t *events, const hand_core_t *hand);
/**
 * @brief Queues transitions since the preceding capture, then stores new state.
 * @param[in,out] events Initialized caller-owned queue.
 * @param[in] hand Borrowed current controller state.
 * @param[in] now_ms Wrapping millisecond timestamp.
 * @note Full queue drops newest events and increments a saturating dropped count.
 * Capture once per tick; transitions occurring and reversing between captures
 * cannot be reconstructed. NULL arguments are ignored.
 */
void hand_events_capture(hand_events_t *events, const hand_core_t *hand, uint32_t now_ms);
/**
 * @brief Serializes and removes the oldest queued event only on successful formatting.
 * @param[in,out] events Initialized queue, single owner.
 * @param[out] output Borrowed writable frame buffer, not retained.
 * @param[in] capacity Buffer bytes including NUL.
 * @return NDJSON byte count excluding NUL, or zero for empty queue/invalid arguments/truncation.
 */
size_t hand_events_pop(hand_events_t *events, char *output, size_t capacity);
#endif /* HAND_EVENTS_H */
