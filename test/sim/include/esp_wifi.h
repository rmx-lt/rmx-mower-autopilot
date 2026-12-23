#pragma once
#include <stdbool.h>
#include "esp_event.h"
#define WIFI_EVENT "wifi"
enum { WIFI_EVENT_AP_STACONNECTED, WIFI_EVENT_AP_STADISCONNECTED };
enum { WIFI_AUTH_OPEN, WIFI_AUTH_WPA2_WPA3_PSK };
enum { WPA3_SAE_PWE_BOTH = 3, WIFI_STORAGE_RAM = 1, WIFI_MODE_AP = 2, WIFI_IF_AP = 1 };
typedef struct { int unused; } wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() {0}
typedef union {
    struct {
        uint8_t ssid[32], password[64], channel, max_connection;
        int authmode, sae_pwe_h2e;
        struct { bool capable; } pmf_cfg;
    } ap;
} wifi_config_t;
esp_err_t esp_wifi_init(const wifi_init_config_t *config);
esp_err_t esp_wifi_set_storage(int storage);
esp_err_t esp_wifi_set_mode(int mode);
esp_err_t esp_wifi_set_config(int interface, wifi_config_t *config);
esp_err_t esp_wifi_start(void);
#define ESP_WIFI_MAX_CONN_NUM 15
typedef struct { uint8_t mac[6]; int8_t rssi; } wifi_sta_info_t;
typedef struct { wifi_sta_info_t sta[ESP_WIFI_MAX_CONN_NUM]; int num; } wifi_sta_list_t;
esp_err_t esp_wifi_ap_get_sta_list(wifi_sta_list_t *out);
