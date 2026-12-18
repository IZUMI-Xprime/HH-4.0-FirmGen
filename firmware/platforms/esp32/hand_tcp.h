/* Static mailboxes between socket service and single controller owner. */
#ifndef HAND_TCP_H
#define HAND_TCP_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/**
 * @brief Reads the synchronized connection generation and active state.
 * @param[out] active Receives connection state; NULL allowed.
 * @return Generation incremented on disconnect and accepted connection.
 */
uint32_t hand_tcp_session(bool *active);
/**
 * @brief Queues bytes only for the specified original session.
 * @param[in] frame Borrowed frame bytes, 1..8191 bytes.
 * @param[in] length Frame length.
 * @param[in] session Original request generation.
 * @return True if queued; false on stale/disconnected/full session.
 */
bool hand_tcp_publish_session(const char *frame, size_t length, uint32_t session);
/** @brief Initializes static TCP mailboxes once before the network task starts. */
void hand_tcp_init(void);
/** @brief Requests socket-owner disconnect on queue saturation.
 * @param[in] session Only this generation may be aborted.
 */
void hand_tcp_abort(uint32_t session);
/** @brief Services nonblocking sockets; called only by network task every 10 ms.
 * @param[in] now_ms Wrapping millisecond clock.
 */
void hand_tcp_poll(unsigned long now_ms);
/** @brief Takes one complete request without waiting.
 * @param[out] line Destination, at least 770 bytes.
 * @param[out] session Receives original request generation; must not be NULL.
 * @return True when a request was copied; false if empty or NULL.
 */
bool hand_tcp_request(char *line, uint32_t *session);
/** @brief Queues a complete output frame without waiting.
 * @param[in] frame Borrowed newline-terminated bytes.
 * @param[in] length Length 1..8191 bytes.
 * @return True if copied; false if disconnected/full/invalid.
 */
bool hand_tcp_publish(const char *frame, size_t length);
/** @brief Counts a fanout event rejected for the current connected session.
 * @param[in] frame Borrowed event bytes.
 * @param[in] length Frame byte count.
 * @return True when queued; false when disconnected or full.
 */
bool hand_tcp_publish_event(const char *frame, size_t length);
#endif /* HAND_TCP_H */
