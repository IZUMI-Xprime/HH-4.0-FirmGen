/* Single-slot deterministic queue matching the platform adapter's mailboxes. */
#ifndef TEST_QUEUE_H
#define TEST_QUEUE_H
#include "FreeRTOS.h"
#include <string.h>
typedef struct { unsigned char *bytes; size_t size; int full; } StaticQueue_t;
typedef StaticQueue_t *QueueHandle_t;
static inline QueueHandle_t xQueueCreateStatic(unsigned count, size_t size, uint8_t *bytes, StaticQueue_t *queue)
{
    (void)count; queue->bytes = bytes; queue->size = size; queue->full = 0; return queue;
}
static inline int xQueueSend(QueueHandle_t queue, const void *item, unsigned wait)
{
    (void)wait; if (queue->full) { return 0; } memcpy(queue->bytes, item, queue->size); queue->full = 1; return 1;
}
static inline int xQueueReceive(QueueHandle_t queue, void *item, unsigned wait)
{
    (void)wait; if (!queue->full) { return 0; } memcpy(item, queue->bytes, queue->size); queue->full = 0; return 1;
}
static inline unsigned uxQueueSpacesAvailable(QueueHandle_t queue) { return queue->full ? 0U : 1U; }
#endif
