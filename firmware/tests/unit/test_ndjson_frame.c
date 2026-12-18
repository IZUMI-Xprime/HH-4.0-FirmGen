/* Host boundary/recovery tests against the production byte collector. */
#include "ndjson_frame.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    ndjson_frame_t frame;
    ndjson_frame_reset(&frame);
    assert(ndjson_frame_feed(NULL, 'x') == NDJSON_INVALID);
    for (unsigned index = 0U; index < NDJSON_MAX_LINE; ++index)
    {
        assert(ndjson_frame_feed(&frame, 'a') == NDJSON_MORE);
    }
    assert(ndjson_frame_feed(&frame, '\n') == NDJSON_READY);
    assert(strlen(frame.line) == NDJSON_MAX_LINE);
    for (unsigned index = 0U; index < NDJSON_MAX_LINE + 1U; ++index)
    {
        assert(ndjson_frame_feed(&frame, 'b') == NDJSON_MORE);
    }
    assert(ndjson_frame_feed(&frame, '\n') == NDJSON_TOO_LONG);
    assert(ndjson_frame_feed(&frame, 0U) == NDJSON_MORE);
    assert(ndjson_frame_feed(&frame, '\n') == NDJSON_INVALID);
    assert(ndjson_frame_feed(&frame, '{') == NDJSON_MORE);
    assert(ndjson_frame_feed(&frame, '}') == NDJSON_MORE);
    assert(ndjson_frame_feed(&frame, '\r') == NDJSON_MORE);
    assert(ndjson_frame_feed(&frame, '\n') == NDJSON_READY);
    assert(strcmp(frame.line, "{}") == 0);
    assert(ndjson_frame_feed(&frame, '\n') == NDJSON_READY);
    puts("PASS NDJSON: 768/769 boundary, invalid NUL, CRLF, recovery, empty line");
    return 0;
}
