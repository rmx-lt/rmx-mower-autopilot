#pragma once
#include "esp_err.h"
esp_err_t esp_netif_init(void);
typedef int esp_netif_t;
#define ESP_NETIF_OP_SET 1
#define ESP_NETIF_ROUTER_SOLICITATION_ADDRESS 3
esp_err_t esp_netif_dhcps_option(esp_netif_t *network, int mode, int option, void *value, uint32_t size);
void *esp_netif_create_default_wifi_ap(void);
