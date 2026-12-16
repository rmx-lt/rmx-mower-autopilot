#pragma once
#define IPPROTO_TCP 6
#define TCP_NODELAY 1
static inline int setsockopt(int fd, int level, int name, const void *value, unsigned size) { return 0; }
