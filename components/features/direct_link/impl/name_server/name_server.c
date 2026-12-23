#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "certificate_name.h"
#include "esp_log.h"
#include "lwip/netif.h"
#include "lwip/tcpip.h"
#include "lwip/udp.h"
#include "name_answer.h"
#include "name_server.h"

#define PORT 53
#define MAX_MESSAGE 512

static const char *TAG = "names";

/* The task of the IP stack calls this, so it must not wait. */
static void answer(void *arg, struct udp_pcb *pcb, struct pbuf *question, const ip_addr_t *from, uint16_t port)
{
    static uint8_t message[MAX_MESSAGE];
    char own[CERTIFICATE_NAME_SIZE];
    certificate_name_read(own);
    size_t size = question->tot_len > sizeof message ? 0 : pbuf_copy_partial(question, message, sizeof message, 0);
    pbuf_free(question);
    size = name_answer_write(message, size, sizeof message, own);
    if (!size) return;
    struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, size, PBUF_RAM);
    if (!out) return;
    pbuf_take(out, message, size);
    udp_sendto(pcb, out, from, port);
    pbuf_free(out);
}

static void listen_to_questions(void *arg)
{
    struct netif *network = netif_find(arg);
    struct udp_pcb *pcb = network ? udp_new() : NULL;
    if (!pcb || udp_bind(pcb, IP_ANY_TYPE, PORT) != ERR_OK) {
        ESP_LOGE(TAG, "the own name gets no answer");
        return;
    }
    udp_bind_netif(pcb, network);
    udp_recv(pcb, answer, NULL);
}

esp_err_t name_server_start(const char *interface)
{
    static bool started;
    static char name[NETIF_NAMESIZE];
    if (started) return ESP_OK;
    const esp_err_t err = certificate_name_init();
    if (err != ESP_OK) return err;
    strlcpy(name, interface, sizeof name);
    started = tcpip_callback(listen_to_questions, name) == ERR_OK;
    return started ? ESP_OK : ESP_ERR_NO_MEM;
}
