/* Byte-stream collector with bounded length and delimiter-based recovery. */
#include "ndjson_frame.h"
#include <string.h>
void ndjson_frame_reset(ndjson_frame_t *frame)
{
    if (frame != NULL)
    {
        memset(frame, 0, sizeof(*frame));
    }
}
ndjson_result_t ndjson_frame_feed(ndjson_frame_t *frame, unsigned char byte)
{
    if (frame == NULL)
    {
        return NDJSON_INVALID;
    }
    if (byte == '\n')
    {
        const ndjson_result_t result = frame->oversized ? NDJSON_TOO_LONG :
            (frame->invalid ? NDJSON_INVALID : NDJSON_READY);
        if ((frame->used > 0U) && (frame->line[frame->used - 1U] == '\r'))
        {
            --frame->used;
        }
        frame->line[frame->used] = '\0';
        frame->used = 0U;
        frame->oversized = false;
        frame->invalid = false;
        return result;
    }
    if (byte == 0U)
    {
        frame->invalid = true;
    }
    if (frame->used < NDJSON_MAX_LINE)
    {
        frame->line[frame->used++] = (char)byte;
    }
    else
    {
        frame->oversized = true;
    }
    return NDJSON_MORE;
}
