#pragma once
#define ERR_OK 0
static inline int tcpip_callback(void (*run)(void *), void *arg) { run(arg); return ERR_OK; }
