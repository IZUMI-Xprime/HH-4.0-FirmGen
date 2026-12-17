/* Bounded portable NDJSON request responder for the safe integration stage. */
#ifndef HAND_PROTOCOL_H
#define HAND_PROTOCOL_H
#include <stddef.h>
#include <stdint.h>
#include "hand_core.h"
/**
 * @brief Binds the single-owner controller state used by request dispatch.
 * @param[in,out] hand Borrowed initialized state retained until next bind; NULL unbinds.
 * @note Call before parsing in the same task. No ownership transfer or allocation.
 */
void hand_protocol_bind(hand_core_t *hand);
/**
 * @brief Serializes an honest intermediate controller status snapshot.
 * @param[out] output Caller-owned buffer, changed only as serialization proceeds.
 * @param[in] capacity Buffer size including NUL; at least 8192 recommended.
 * @param[in] now_ms Wrapping timestamp in milliseconds.
 * @return Frame bytes including newline, excluding NUL, or zero on error/truncation.
 * @pre State bound with hand_protocol_bind; single-owner task only.
 * @note Incomplete hardware integration is explicitly reported as controller_ready=false.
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
 * Supports PING/HELLO/status, global safety/enable controls, MANUAL/CAMERA/SAFE,
 * absolute single/multi targets, OPEN/CLOSE, grip scaling, linear/trapezoid profiles,
 * hold/stop camera loss and presence selection/rescan. Other operations remain
 * unavailable. This incomplete integration has not been hardware validated.
 * Literal top-level id tokens are copied without numeric conversion; escaped id
 * key spellings are not yet supported. Duplicate literal id keys are rejected.
 */
size_t hand_protocol_reply(const char *line, char *output, size_t capacity, uint32_t now_ms);
#endif /* HAND_PROTOCOL_H */
