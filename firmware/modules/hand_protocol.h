/* Bounded portable NDJSON request responder for the hand controller. */
#ifndef HAND_PROTOCOL_H
#define HAND_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "hand_core.h"
/**
 * @brief Binds the single-owner controller state used by request dispatch.
 * @param[in,out] hand Borrowed initialized state retained until next bind; NULL unbinds.
 * @note Call before parsing in the same task. No ownership transfer or allocation.
 */
void hand_protocol_bind(hand_core_t *hand);
/** @brief Optional callback invoked after accepted endpoint calibration updates. */
typedef void (*hand_cal_save_fn)(const hand_core_t *hand);
void hand_protocol_set_cal_save_hook(hand_cal_save_fn hook);
/**
 * @brief Serializes the controller status snapshot matching the shared protocol.
 * @param[out] output Caller-owned buffer, changed only as serialization proceeds.
 * @param[in] capacity Buffer size including NUL; at least 8192 recommended.
 * @param[in] now_ms Wrapping timestamp in milliseconds.
 * @return Frame bytes including newline, excluding NUL, or zero on error/truncation.
 * @pre State bound with hand_protocol_bind; single-owner task only.
 */
size_t hand_protocol_telemetry(char *output, size_t capacity, uint32_t now_ms);
/**
 * @brief Validates a JSON request and writes one bounded newline-terminated response.
 * @param[in] line Borrowed NUL-terminated request, at most 768 bytes.
 * @param[out] output Caller-owned response buffer; contents valid on nonzero return.
 * @param[in] capacity Output bytes including terminating NUL.
 * @param[in] now_ms Wrapping millisecond timestamp.
 * @return Response byte count excluding NUL, or zero on invalid pointer/capacity.
 * @note Uses a fixed private parse arena, not heap. Single-owner task only.
 * Implements PING/HELLO/status/config/gestures, global and scoped safety/enable,
 * all modes, absolute/multi targets, JOG, OPEN/CLOSE, poses, gestures, grip and
 * motion profiles, speeds, RAM calibration and finger selection/rescan.
 * Literal top-level id tokens are copied without numeric conversion.
 */
size_t hand_protocol_reply(const char *line, char *output, size_t capacity, uint32_t now_ms);
/**
 * @brief Dispatches with normal-response admission; safety commands bypass normal limit.
 * @param[in] line Borrowed request.
 * @param[out] output Response destination.
 * @param[in] capacity Destination bytes.
 * @param[in] now_ms Current wrapping milliseconds.
 * @param[in] normal_room False rejects non-safety commands with BUSY before mutation.
 * @return Serialized response length or zero on serialization failure.
 * @pre Caller reserves one output slot (including safety reserve) before calling.
 */
size_t hand_protocol_reply_admitted(const char *line, char *output, size_t capacity,
                                   uint32_t now_ms, bool normal_room);
/**
 * @brief Snapshots any changed protection, mode, gesture or presence states into
 * the bounded event queue so rapid transitions are not coalesced under TX backpressure.
 * @param[in] now_ms Wrapping timestamp in milliseconds.
 */
void hand_protocol_poll_events(uint32_t now_ms);
/**
 * @brief Emits one queued state-change event as a bounded NDJSON frame.
 * @param[out] output Borrowed writable destination.
 * @param[in] capacity Destination bytes including NUL.
 * @param[in] now_ms Wrapping timestamp milliseconds.
 * @return Frame bytes excluding NUL, or zero when queue is empty/error.
 * @pre Controller is bound; single owner. Repeated calls drain queued events.
 */
size_t hand_protocol_event(char *output, size_t capacity, uint32_t now_ms);
#endif /* HAND_PROTOCOL_H */
