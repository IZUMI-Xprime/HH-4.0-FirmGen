/* Per-session bounded NDJSON framing; no allocation, parsing or hardware access. */
#ifndef NDJSON_FRAME_H
#define NDJSON_FRAME_H
#include <stdbool.h>
#include <stddef.h>
#define NDJSON_MAX_LINE (768U)
typedef struct
{
    char line[NDJSON_MAX_LINE + 1U];
    size_t used;
    bool oversized, invalid;
} ndjson_frame_t;
typedef enum { NDJSON_MORE, NDJSON_READY, NDJSON_TOO_LONG, NDJSON_INVALID } ndjson_result_t;
/**
 * @brief Clears a session collector, discarding an incomplete old frame.
 * @param[out] frame Caller-owned collector; NULL ignored.
 */
void ndjson_frame_reset(ndjson_frame_t *frame);
/**
 * @brief Adds one byte, retaining the completed line until the next call.
 * @param[in,out] frame Initialized single-owner collector.
 * @param[in] byte Received octet; LF completes and optional terminal CR is removed.
 * @return MORE while collecting, READY for a complete line, TOO_LONG once at LF
 * after exceeding 768 bytes, INVALID for embedded NUL or NULL frame.
 * @note Oversized/invalid frames are drained through LF, never execute a prefix.
 */
ndjson_result_t ndjson_frame_feed(ndjson_frame_t *frame, unsigned char byte);
#endif /* NDJSON_FRAME_H */
