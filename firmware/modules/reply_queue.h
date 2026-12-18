/* Single-owner bounded session output queue; two slots reserved for safety replies. */
#ifndef REPLY_QUEUE_H
#define REPLY_QUEUE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define REPLY_QUEUE_SLOTS (4U)
#define REPLY_QUEUE_RESERVED (2U)
#define REPLY_FRAME_BYTES (8192U)
typedef struct { size_t length; char bytes[REPLY_FRAME_BYTES]; } reply_frame_t;
typedef struct
{
    reply_frame_t frames[REPLY_QUEUE_SLOTS];
    size_t head, count, offset;
    uint32_t session;
} reply_queue_t;
/** @brief Discards all output at an explicit session boundary.
 * @param[out] queue Owned queue, non-NULL.
 * @param[in] session New session generation.
 */
void reply_queue_reset(reply_queue_t *queue, uint32_t session);
/** @brief Tests capacity without changing queue state.
 * @param[in] queue Owned queue.
 * @param[in] safety True permits use of the reserved slots.
 * @return True if one frame can be added.
 */
bool reply_queue_room(const reply_queue_t *queue, bool safety);
/** @brief Copies one complete frame; never evicts an older or partial frame.
 * @param[in,out] queue Owned queue.
 * @param[in] bytes Borrowed newline-terminated frame.
 * @param[in] length Frame bytes, 1..8191.
 * @param[in] session Original generation, must match queue.
 * @param[in] safety True uses reserved capacity.
 * @return False on full/stale/invalid arguments, with no mutation.
 */
bool reply_queue_push(reply_queue_t *queue, const char *bytes, size_t length, uint32_t session, bool safety);
/** @brief Obtains the unsent suffix of the oldest frame.
 * @param[in] queue Owned queue.
 * @param[out] length Receives remaining bytes; required.
 * @return Borrowed pointer or NULL when empty/invalid.
 */
const char *reply_queue_peek(const reply_queue_t *queue, size_t *length);
/** @brief Commits a successful partial or complete platform write.
 * @param[in,out] queue Owned queue.
 * @param[in] written Bytes actually accepted, no more than peek length.
 * @return False on invalid amount; true otherwise. Zero preserves state.
 */
bool reply_queue_advance(reply_queue_t *queue, size_t written);
#endif
