/* Executes actual ESP32 TCP adapter against controlled RTOS/socket seams. */
#include "hand_tcp.h"
#include "reply_queue.h"
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "lwip/sockets.h"
static int accept_ready = 1, peer_closed, send_budget;
static char transmitted[128];
static size_t transmitted_size;
int socket(int domain, int type, int protocol) { (void)domain; (void)type; (void)protocol; return 10; }
int bind(int fd, const struct sockaddr *address, unsigned length) { (void)fd; (void)address; (void)length; return 0; }
int listen(int fd, int backlog) { (void)fd; (void)backlog; return 0; }
int fcntl(int fd, int command, ...) { (void)fd; (void)command; return 0; }
int close(int fd) { (void)fd; return 0; }
int accept(int fd, struct sockaddr *address, unsigned *length)
{
    (void)fd; (void)address; (void)length;
    if (accept_ready) { accept_ready = 0; return 11; }
    errno = EAGAIN; return -1;
}
int send(int fd, const void *bytes, size_t length, int flags)
{
    (void)fd; (void)flags;
    if (send_budget == 0) { errno = EAGAIN; return -1; }
    size_t amount = length < (size_t)send_budget ? length : (size_t)send_budget;
    assert(transmitted_size + amount <= sizeof(transmitted));
    memcpy(transmitted + transmitted_size, bytes, amount); transmitted_size += amount;
    return (int)amount;
}
int recv(int fd, void *bytes, size_t length, int flags)
{
    (void)fd; (void)bytes; (void)length; (void)flags;
    if (peer_closed) { peer_closed = 0; return 0; }
    errno = EAGAIN; return -1;
}
int main(void)
{
    static reply_queue_t replies;
    reply_queue_reset(&replies, 7U);
    assert(reply_queue_push(&replies, "a\n", 2U, 7U, false));
    assert(reply_queue_push(&replies, "b\n", 2U, 7U, false));
    assert(!reply_queue_room(&replies, false));
    assert(reply_queue_push(&replies, "STOP\n", 5U, 7U, true));
    assert(reply_queue_push(&replies, "ESTOP\n", 6U, 7U, true));
    assert(!reply_queue_room(&replies, true));
    size_t length;
    assert(reply_queue_peek(&replies, &length)[0] == 'a' && length == 2U);
    assert(reply_queue_advance(&replies, 1U));
    assert(reply_queue_peek(&replies, &length)[0] == '\n' && length == 1U);
    assert(!reply_queue_advance(&replies, 2U));
    reply_queue_reset(&replies, 8U);
    assert(!reply_queue_push(&replies, "stale\n", 6U, 7U, true));
    assert(reply_queue_peek(&replies, &length) == NULL);
    hand_tcp_init(); hand_tcp_poll(0U);
    bool active; uint32_t first = hand_tcp_session(&active); assert(active);
    assert(hand_tcp_publish_session("abc\n", 4U, first));
    hand_tcp_poll(1U); assert(transmitted_size == 0U);
    send_budget = 2; hand_tcp_poll(2U); hand_tcp_poll(3U);
    assert(transmitted_size == 4U && memcmp(transmitted, "abc\n", 4U) == 0);
    assert(hand_tcp_publish_session("old\n", 4U, first));
    peer_closed = 1; hand_tcp_poll(4U);
    assert(!hand_tcp_session(&active) || !active); assert(!active);
    accept_ready = 1; hand_tcp_poll(5U);
    uint32_t second = hand_tcp_session(&active); assert(active && first != second);
    assert(!hand_tcp_publish_session("stale\n", 6U, first));
    assert(hand_tcp_publish_session("new\n", 4U, second));
    hand_tcp_poll(6U); hand_tcp_poll(7U);
    assert(memcmp(transmitted + transmitted_size - 4U, "new\n", 4U) == 0);
    send_budget = 0; assert(hand_tcp_publish_session("stall\n", 6U, second));
    hand_tcp_poll(8U); hand_tcp_poll(5008U);
    (void)hand_tcp_session(&active); assert(!active);
    accept_ready = 1; hand_tcp_poll(5009U); second = hand_tcp_session(&active);
    hand_tcp_abort(first); hand_tcp_poll(5010U); (void)hand_tcp_session(&active); assert(active);
    hand_tcp_abort(second); hand_tcp_poll(5011U); (void)hand_tcp_session(&active); assert(!active);
    puts("PASS platform TCP: partial/EAGAIN, disconnect/reconnect, stale replies, stall/abort; reply reserve and reset");
    return 0;
}
