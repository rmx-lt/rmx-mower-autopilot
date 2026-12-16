#pragma once
#include <stddef.h>
#include <stdint.h>
typedef int ip_addr_t;
struct udp_pcb { int port; };
struct pbuf { size_t tot_len; uint8_t data[512]; };
typedef void (*udp_recv_fn)(void *arg, struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *from, uint16_t port);
#define IP_ANY_TYPE NULL
#define PBUF_TRANSPORT 0
#define PBUF_RAM 0
struct udp_pcb *udp_new(void);
int udp_bind(struct udp_pcb *pcb, const ip_addr_t *address, uint16_t port);
void udp_recv(struct udp_pcb *pcb, udp_recv_fn run, void *arg);
int udp_sendto(struct udp_pcb *pcb, struct pbuf *p, const ip_addr_t *to, uint16_t port);
struct pbuf *pbuf_alloc(int layer, size_t size, int type);
void pbuf_free(struct pbuf *p);
size_t pbuf_copy_partial(const struct pbuf *p, void *to, size_t size, size_t offset);
int pbuf_take(struct pbuf *p, const void *from, size_t size);
