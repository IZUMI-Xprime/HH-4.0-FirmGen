/* Minimal socket seam for host execution of hand_tcp.c, not target firmware. */
#ifndef TEST_SOCKETS_H
#define TEST_SOCKETS_H
#include <stddef.h>
#include <stdint.h>
#define AF_INET 2
#define SOCK_STREAM 1
#define IPPROTO_IP 0
#define INADDR_ANY 0U
struct in_addr { uint32_t s_addr; };
struct sockaddr { unsigned short family; };
struct sockaddr_in { unsigned short sin_family, sin_port; struct in_addr sin_addr; };
static inline uint16_t htons(uint16_t value) { return value; }
static inline uint32_t htonl(uint32_t value) { return value; }
int socket(int domain, int type, int protocol);
int bind(int descriptor, const struct sockaddr *address, unsigned length);
int listen(int descriptor, int backlog);
int accept(int descriptor, struct sockaddr *address, unsigned *length);
int send(int descriptor, const void *bytes, size_t length, int flags);
int recv(int descriptor, void *bytes, size_t length, int flags);
#endif
