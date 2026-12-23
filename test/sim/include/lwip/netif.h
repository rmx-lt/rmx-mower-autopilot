#pragma once
#include "lwip/udp.h"
#define NETIF_NAMESIZE 6
struct netif { char name[NETIF_NAMESIZE]; };
struct netif *netif_find(const char *name);
void udp_bind_netif(struct udp_pcb *pcb, const struct netif *network);
