#include "net.h"

#include <string.h>

bool net_set_nonblocking(intptr_t s)
{
#ifdef _WIN32
    u_long on = 1;
    return ioctlsocket(SOCK(s), FIONBIO, &on) == 0;
#else
    int flags = fcntl(SOCK(s), F_GETFL, 0);
    return flags >= 0 && fcntl(SOCK(s), F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

connect_t net_connect(intptr_t *s, const char *ip, uint16_t port)
{
    struct sockaddr_in to;
    memset(&to, 0, sizeof(to));
    to.sin_family = AF_INET;
    to.sin_port = htons(port);
    *s = NO_SOCKET;
    if (inet_pton(AF_INET, ip, &to.sin_addr) != 1) return CONNECT_FAILED;

    *s = (intptr_t)socket(AF_INET, SOCK_STREAM, 0);
    if (*s == NO_SOCKET || !net_set_nonblocking(*s)) return CONNECT_FAILED;
    if (connect(SOCK(*s), (struct sockaddr *)&to, sizeof(to)) == 0) return CONNECT_DONE;
    return IN_PROGRESS(socket_error()) ? CONNECT_WAITING : CONNECT_FAILED;
}

connect_t net_check_connect(intptr_t s)
{
    fd_set writable, failed;
    struct timeval no_wait = {0, 0};
    int error = 0;
    socklen_t size = sizeof(error);
    FD_ZERO(&writable);
    FD_ZERO(&failed);
    FD_SET(SOCK(s), &writable);
    FD_SET(SOCK(s), &failed); /* Windows reports refusals here */
    if (select((int)s + 1, NULL, &writable, &failed, &no_wait) <= 0) return CONNECT_WAITING;
    getsockopt(SOCK(s), SOL_SOCKET, SO_ERROR, (char *)&error, &size);
    return error == 0 && FD_ISSET(SOCK(s), &writable) ? CONNECT_DONE : CONNECT_FAILED;
}
