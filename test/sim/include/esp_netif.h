#pragma once
#include <stdbool.h>
#include "esp_err.h"
esp_err_t esp_netif_init(void);
typedef int esp_netif_t;
#define ESP_NETIF_OP_SET 1
#define ESP_NETIF_ROUTER_SOLICITATION_ADDRESS 3
esp_err_t esp_netif_dhcps_option(esp_netif_t *network, int mode, int option, void *value, uint32_t size);
void *esp_netif_create_default_wifi_ap(void);
bool esp_netif_is_netif_up(esp_netif_t *network);
typedef struct { uint8_t mac[6]; struct { uint32_t addr; } ip; } esp_netif_pair_mac_ip_t;
esp_err_t esp_netif_dhcps_get_clients_by_mac(esp_netif_t *network, int count, esp_netif_pair_mac_ip_t *pair);
esp_err_t esp_netif_get_netif_impl_name(esp_netif_t *network, char *name);
