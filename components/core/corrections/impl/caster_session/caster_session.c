#include "caster_session.h"
#include <errno.h>
#include <stdio.h>
#include "lwip/netdb.h"
#include "lwip/sockets.h"

static int s_socket = -1;

static bool connect_within(const struct addrinfo *to, struct timeval limit)
{
    fcntl(s_socket, F_SETFL, O_NONBLOCK);
    if (connect(s_socket, to->ai_addr, to->ai_addrlen) != 0) {
        if (errno != EINPROGRESS) return false;
        fd_set ready;
        FD_ZERO(&ready);
        FD_SET(s_socket, &ready);
        int error = 0;
        socklen_t size = sizeof error;
        if (select(s_socket + 1, NULL, &ready, NULL, &limit) != 1) return false;
        if (getsockopt(s_socket, SOL_SOCKET, SO_ERROR, &error, &size) != 0 || error) return false;
    }
    fcntl(s_socket, F_SETFL, 0);
    return true;
}

bool caster_session_open(const char *host, unsigned port)
{
    static const struct timeval send_limit = {.tv_sec = 10}, receive_limit = {.tv_usec = 500000};
    static const struct addrinfo wanted = {.ai_family = AF_INET, .ai_socktype = SOCK_STREAM};
    struct addrinfo *found = NULL;
    char text[12];
    snprintf(text, sizeof text, "%u", port);
    if (getaddrinfo(host, text, &wanted, &found) != 0 || !found) return false;
    s_socket = socket(found->ai_family, found->ai_socktype, 0);
    const bool open = s_socket >= 0 && connect_within(found, send_limit) &&
                      setsockopt(s_socket, SOL_SOCKET, SO_SNDTIMEO, &send_limit, sizeof send_limit) == 0 &&
                      setsockopt(s_socket, SOL_SOCKET, SO_RCVTIMEO, &receive_limit, sizeof receive_limit) == 0;
    freeaddrinfo(found);
    return open;
}

bool caster_session_send(const char *data, size_t size)
{
    while (size) {
        const int sent = send(s_socket, data, size, 0);
        if (sent <= 0) return false;
        data += sent;
        size -= sent;
    }
    return true;
}

int caster_session_receive(void *out, size_t size)
{
    const int got = recv(s_socket, out, size, 0);
    if (got > 0) return got;
    return got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK) ? 0 : -1;
}

void caster_session_close(void)
{
    if (s_socket >= 0) closesocket(s_socket);
    s_socket = -1;
}
