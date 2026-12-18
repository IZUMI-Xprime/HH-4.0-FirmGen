/* Bounded FIFO preserves frame continuity across partial and zero-progress writes. */
#include "reply_queue.h"
#include <string.h>
void reply_queue_reset(reply_queue_t *queue, uint32_t session)
{
    if (queue != NULL)
    {
        queue->head = 0U;
        queue->count = 0U;
        queue->offset = 0U;
        queue->session = session;
    }
}
bool reply_queue_room(const reply_queue_t *queue, bool safety)
{
    return queue != NULL && queue->count < (safety ? REPLY_QUEUE_SLOTS : REPLY_QUEUE_SLOTS - REPLY_QUEUE_RESERVED);
}
bool reply_queue_push(reply_queue_t *queue, const char *bytes, size_t length, uint32_t session, bool safety)
{
    if (!reply_queue_room(queue, safety) || bytes == NULL || length == 0U ||
        length >= REPLY_FRAME_BYTES || session != queue->session || bytes[length - 1U] != '\n')
    {
        return false;
    }
    reply_frame_t *frame = &queue->frames[(queue->head + queue->count) % REPLY_QUEUE_SLOTS];
    memcpy(frame->bytes, bytes, length);
    frame->length = length;
    ++queue->count;
    return true;
}
const char *reply_queue_peek(const reply_queue_t *queue, size_t *length)
{
    if (length == NULL)
    {
        return NULL;
    }
    *length = 0U;
    if (queue == NULL || queue->count == 0U)
    {
        return NULL;
    }
    *length = queue->frames[queue->head].length - queue->offset;
    return queue->frames[queue->head].bytes + queue->offset;
}
bool reply_queue_advance(reply_queue_t *queue, size_t written)
{
    size_t remaining;
    if (reply_queue_peek(queue, &remaining) == NULL || written > remaining)
    {
        return false;
    }
    queue->offset += written;
    if (written == remaining)
    {
        queue->head = (queue->head + 1U) % REPLY_QUEUE_SLOTS;
        --queue->count;
        queue->offset = 0U;
    }
    return true;
}
