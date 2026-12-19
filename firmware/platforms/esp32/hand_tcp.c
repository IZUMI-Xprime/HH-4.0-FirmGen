/* Single-client nonblocking TCP with static single-frame cross-task mailboxes. */
#include "hand_tcp.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include "lwip/sockets.h"
#include "lwip/tcp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "app_config.h"
#include "ndjson_frame.h"

typedef struct { uint32_t generation; char line[770]; } tcp_request_t;
typedef struct { uint32_t generation; size_t length; char bytes[8192]; } tcp_frame_t;
static StaticQueue_t rx_storage, tx_storage;
static uint8_t rx_bytes[sizeof(tcp_request_t)], tx_bytes[sizeof(tcp_frame_t)];
static QueueHandle_t rx_queue, tx_queue;
static int listener = -1, client = -1;
static uint32_t generation;
static portMUX_TYPE session_lock = portMUX_INITIALIZER_UNLOCKED;
static bool connected;
static uint32_t event_losses;
static uint32_t loss_session;

bool hand_tcp_publish_event(const char *frame, size_t length)
{
    bool active;
    const uint32_t session = hand_tcp_session(&active);
    if (loss_session != session)
    {
        loss_session = session;
        event_losses = 0U;
    }
    if (!active)
    {
        return false;
    }
    if (event_losses != 0U)
    {
        char notice[192];
        const int count = snprintf(notice, sizeof(notice),
            "{\"type\":\"event\",\"event\":\"tcp_event_loss\",\"session\":%lu,\"dropped\":%lu}\n",
            (unsigned long)session, (unsigned long)event_losses);
        if (count > 0 && (size_t)count < sizeof(notice) &&
            hand_tcp_publish_session(notice, (size_t)count, session))
        {
            event_losses = 0U;
        }
    }
    const bool queued = hand_tcp_publish_session(frame, length, session);
    if (!queued && event_losses < UINT32_MAX)
    {
        ++event_losses;
    }
    return queued;
}
static bool abort_requested;
void hand_tcp_abort(uint32_t session)
{
    portENTER_CRITICAL(&session_lock);
    if (connected && session == generation)
    {
        abort_requested = true;
    }
    portEXIT_CRITICAL(&session_lock);
}
static ndjson_frame_t collector;
static tcp_frame_t pending;
static size_t sent;
static uint32_t progress_ms;

void hand_tcp_init(void)
{
    rx_queue = xQueueCreateStatic(1U, sizeof(tcp_request_t), rx_bytes, &rx_storage);
    tx_queue = xQueueCreateStatic(1U, sizeof(tcp_frame_t), tx_bytes, &tx_storage);
}

/* Session changes invalidate queued old-client traffic; no auto-arm on reconnect. */
static void hand_tcp_disconnect(void)
{
    if (client >= 0)
    {
        (void)close(client);
    }
    client = -1;
    portENTER_CRITICAL(&session_lock);
    connected = false;
    abort_requested = false;
    ++generation;
    portEXIT_CRITICAL(&session_lock);
    pending.length = 0U;
    sent = 0U;
    ndjson_frame_reset(&collector);
}

bool hand_tcp_request(char *line, uint32_t *session)
{
    tcp_request_t request;
    if ((line == NULL) || (session == NULL) || (rx_queue == NULL) || (xQueueReceive(rx_queue, &request, 0U) != pdTRUE))
    {
        return false;
    }
    portENTER_CRITICAL(&session_lock);
    const bool valid = connected && request.generation == generation;
    portEXIT_CRITICAL(&session_lock);
    if (valid)
    {
        memcpy(line, request.line, sizeof(request.line));
        *session = request.generation;
    }
    return valid;
}

uint32_t hand_tcp_session(bool *active)
{
    portENTER_CRITICAL(&session_lock);
    const uint32_t session = generation;
    if (active != NULL)
    {
        *active = connected;
    }
    portEXIT_CRITICAL(&session_lock);
    return session;
}

bool hand_tcp_publish(const char *frame, size_t length)
{
    return hand_tcp_publish_session(frame, length, hand_tcp_session(NULL));
}

bool hand_tcp_publish_session(const char *frame, size_t length, uint32_t session)
{
    if ((frame == NULL) || (length == 0U) || (length >= sizeof(pending.bytes)) || (tx_queue == NULL))
    {
        return false;
    }
    static tcp_frame_t outgoing; /* Single controller-task producer. */
    portENTER_CRITICAL(&session_lock);
    const bool active = connected && generation == session;
    outgoing.generation = session;
    portEXIT_CRITICAL(&session_lock);
    if (!active)
    {
        return false;
    }
    outgoing.length = length;
    memcpy(outgoing.bytes, frame, length);
    return xQueueSend(tx_queue, &outgoing, 0U) == pdTRUE;
}

void hand_tcp_poll(unsigned long timestamp_ms)
{
    const uint32_t now_ms = (uint32_t)timestamp_ms;
    portENTER_CRITICAL(&session_lock);
    const bool should_abort = abort_requested;
    portEXIT_CRITICAL(&session_lock);
    if (should_abort)
    {
        hand_tcp_disconnect();
        return;
    }
    if (listener < 0)
    {
        listener = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
        if (listener < 0)
        {
            return;
        }
        const struct sockaddr_in address = {
            .sin_family = AF_INET, .sin_port = htons(APP_TCP_PORT), .sin_addr.s_addr = htonl(INADDR_ANY)
        };
        const int reuse = 1;
        if ((setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) ||
            (fcntl(listener, F_SETFL, O_NONBLOCK) < 0) ||
            (bind(listener, (const struct sockaddr *)&address, sizeof(address)) < 0) ||
            (listen(listener, 1) < 0))
        {
            (void)close(listener);
            listener = -1;
            return;
        }
    }
    if (client < 0)
    {
        client = accept(listener, NULL, NULL);
        if (client < 0)
        {
            return;
        }
        const int no_delay = 1;
        if ((setsockopt(client, IPPROTO_TCP, TCP_NODELAY, &no_delay, sizeof(no_delay)) < 0) ||
            (fcntl(client, F_SETFL, O_NONBLOCK) < 0))
        {
            hand_tcp_disconnect();
            return;
        }
        portENTER_CRITICAL(&session_lock);
        ++generation;
        connected = true;
        portEXIT_CRITICAL(&session_lock);
        progress_ms = now_ms;
        ndjson_frame_reset(&collector);
    }
    if (sent >= pending.length)
    {
        if (xQueueReceive(tx_queue, &pending, 0U) == pdTRUE)
        {
            sent = 0U;
            progress_ms = now_ms;
            if (pending.generation != generation)
            {
                pending.length = 0U;
            }
        }
    }
    if (sent < pending.length)
    {
        const int written = send(client, pending.bytes + sent, pending.length - sent, 0);
        if (written > 0)
        {
            sent += (size_t)written;
            progress_ms = now_ms;
        }
        else if ((written < 0) && (errno != EAGAIN) && (errno != EWOULDBLOCK) && (errno != EINTR))
        {
            hand_tcp_disconnect();
            return;
        }
        if ((uint32_t)(now_ms - progress_ms) >= APP_TCP_STALL_MS)
        {
            hand_tcp_disconnect();
            return;
        }
    }
    for (unsigned budget = 0U; budget < 128U; ++budget)
    {
        if (uxQueueSpacesAvailable(rx_queue) == 0U)
        {
            break;
        }
        unsigned char byte;
        const int received = recv(client, &byte, 1U, 0);
        if (received == 0)
        {
            hand_tcp_disconnect();
            break;
        }
        if (received < 0)
        {
            if ((errno != EAGAIN) && (errno != EWOULDBLOCK) && (errno != EINTR))
            {
                hand_tcp_disconnect();
            }
            break;
        }
        const ndjson_result_t result = ndjson_frame_feed(&collector, byte);
        if (result != NDJSON_MORE)
        {
            tcp_request_t request = {.generation = generation};
            if (result == NDJSON_READY)
            {
                memcpy(request.line, collector.line, strlen(collector.line) + 1U);
            }
            else if (result == NDJSON_TOO_LONG)
            {
                memset(request.line, ' ', sizeof(request.line) - 1U);
                request.line[sizeof(request.line) - 1U] = '\0';
            }
            else
            {
                memcpy(request.line, "!", 2U);
            }
            if (xQueueSend(rx_queue, &request, 0U) != pdTRUE)
            {
                hand_tcp_disconnect();
            }
            break;
        }
    }
}
