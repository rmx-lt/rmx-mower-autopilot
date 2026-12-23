#pragma once
#include "lwip/sockets.h"
struct addrinfo { int ai_family, ai_socktype; struct sockaddr *ai_addr; socklen_t ai_addrlen; };
#define getaddrinfo sim_getaddrinfo
#define freeaddrinfo sim_freeaddrinfo
int sim_getaddrinfo(const char *host, const char *port, const struct addrinfo *wanted, struct addrinfo **out);
void sim_freeaddrinfo(struct addrinfo *list);
