#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/time.h>
#define IPPROTO_TCP 6
#define TCP_NODELAY 1
#define SOL_SOCKET 2
#define SO_LINGER 3
struct ifreq { char ifr_name[6]; };
struct linger { int l_onoff, l_linger; };
int sim_setsockopt(int fd, int level, int name, const void *value, unsigned size);
#define setsockopt sim_setsockopt
#define AF_INET 2
#define AF_INET6 10
typedef unsigned socklen_t;
struct sockaddr { int family; };
struct sockaddr_in { int sin_family; struct { uint32_t s_addr; } sin_addr; };
struct sockaddr_in6 { int sin6_family; uint8_t sin6_addr[16]; };
int sim_getpeername(int fd, struct sockaddr *out, socklen_t *size);
#define getpeername sim_getpeername
#undef FD_ZERO
#undef FD_SET
#undef F_GETFL
#undef F_SETFL
#undef O_NONBLOCK
#define fd_set sim_fd_set
#define select sim_select
#define fcntl sim_fcntl
#define FD_ZERO(set) (*(set) = 0)
#define FD_SET(fd, set) (*(set) = (fd))
#define F_GETFL 3
#define F_SETFL 4
#define O_NONBLOCK 1
typedef int sim_fd_set;
int sim_select(int count, sim_fd_set *read, sim_fd_set *write, sim_fd_set *except, struct timeval *wait);
static inline int sim_fcntl(int fd, int command, int value) { return 0; }
