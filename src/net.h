/* Socket differences between Windows and Linux. Include before other headers. */
#ifndef NET_H
#define NET_H

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
typedef int socklen_t;
#define close_socket closesocket
#define socket_error() WSAGetLastError()
#define WOULD_BLOCK(e) ((e) == WSAEWOULDBLOCK)
#define IN_PROGRESS(e) ((e) == WSAEWOULDBLOCK)
#define SOCK(s) ((SOCKET)(s))
#define SEND_FLAGS 0
#else
#define _POSIX_C_SOURCE 200809L
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#define close_socket close
#define socket_error() errno
#define WOULD_BLOCK(e) ((e) == EAGAIN || (e) == EWOULDBLOCK)
#define IN_PROGRESS(e) ((e) == EINPROGRESS)
#define SOCK(s) ((int)(s))
#define SEND_FLAGS MSG_NOSIGNAL
#endif

#include <stdbool.h>
#include <stdint.h>

#define NO_SOCKET ((intptr_t)-1)

typedef enum { CONNECT_WAITING, CONNECT_DONE, CONNECT_FAILED } connect_t;

bool net_set_nonblocking(intptr_t s);
/* Starts a TCP connection. *s must be closed by the caller unless it is NO_SOCKET. */
connect_t net_connect(intptr_t *s, const char *ip, uint16_t port);
connect_t net_check_connect(intptr_t s);

#endif
