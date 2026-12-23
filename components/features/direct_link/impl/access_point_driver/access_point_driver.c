#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include "access_point_driver.h"
#include "esp_event.h"
#include "esp_hosted.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define CHANNEL 6
#define START_MS 3000
#define POLL_MS 20
#define ANSWER_SIZE 1024 /* the answer of esp_hosted takes 400 */

static const char *TAG = "wifi";
static volatile bool s_open;
static volatile int s_clients; /* only the task of the events writes it */
static esp_netif_t *s_network;

static void log_client(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "a client joined");
        s_clients = s_clients + 1;
    }
    if (id == WIFI_EVENT_AP_STADISCONNECTED) {
        ESP_LOGI(TAG, "a client left");
        if (s_clients) s_clients = s_clients - 1;
    }
}

static void log_chip_version(void)
{
    esp_hosted_coprocessor_fwver_t chip;
    if (esp_hosted_get_coprocessor_fwversion(&chip) != ESP_OK) {
        ESP_LOGW(TAG, "the Wi-Fi chip does not tell its firmware version");
        return;
    }
    ESP_LOGI(TAG, "firmware of the Wi-Fi chip %" PRIu32 ".%" PRIu32 ".%" PRIu32 ", this side %d.%d.%d", chip.major1, chip.minor1, chip.patch1,
             ESP_HOSTED_VERSION_MAJOR_1, ESP_HOSTED_VERSION_MINOR_1, ESP_HOSTED_VERSION_PATCH_1);
}

esp_err_t access_point_driver_open(const char *name, const char *password)
{
    if (s_open) return ESP_OK;
    esp_err_t err = esp_netif_init();
    if (err == ESP_OK) err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err; /* the internet connection also creates the loop */
    s_network = esp_netif_create_default_wifi_ap();
    if (!s_network) return ESP_ERR_NO_MEM;
    /* Without a router in the address offer, a phone keeps its mobile internet. */
    uint8_t router = 0;
    err = esp_netif_dhcps_option(s_network, ESP_NETIF_OP_SET, ESP_NETIF_ROUTER_SOLICITATION_ADDRESS, &router, sizeof router);
    if (err != ESP_OK) return err;

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init);
    if (err != ESP_OK) return err;
    log_chip_version();

    wifi_config_t config = {.ap = {.channel = CHANNEL,
                                   .max_connection = 4,
                                   .authmode = WIFI_AUTH_WPA2_WPA3_PSK,
                                   .sae_pwe_h2e = WPA3_SAE_PWE_BOTH,
                                   .pmf_cfg = {.capable = true}}};
    strlcpy((char *)config.ap.ssid, name, sizeof config.ap.ssid);
    strlcpy((char *)config.ap.password, password, sizeof config.ap.password);
    err = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, log_client, NULL);
    if (err == ESP_OK) err = esp_wifi_set_storage(WIFI_STORAGE_RAM); /* the password has one home, in our own storage */
    if (err == ESP_OK) err = esp_wifi_set_mode(WIFI_MODE_AP);
    if (err == ESP_OK) err = esp_wifi_set_config(WIFI_IF_AP, &config);
    if (err == ESP_OK) err = esp_wifi_start();
    if (err == ESP_OK) ESP_LOGI(TAG, "network %s is open", name);
    s_open = err == ESP_OK;
    return err;
}

/* shortcut: esp_hosted 2.13.1 reads address 0 when the chip does not answer in 5 s, and the mower restarts. It takes this empty answer
 * as a failure, and frees it. Remove it with a version that looks at the answer first. */
static void *s_empty_answer;
void *__real_rpc_slaveif_wifi_ap_get_sta_list(void *request);
void *__wrap_rpc_slaveif_wifi_ap_get_sta_list(void *request)
{
    void *answer = __real_rpc_slaveif_wifi_ap_get_sta_list(request);
    if (answer) return answer;
    answer = s_empty_answer;
    s_empty_answer = NULL;
    return answer;
}

int access_point_driver_ioctl_signal(uint32_t address)
{
    wifi_sta_list_t list = {0};
    if (!s_open) return 0;
    if (!s_empty_answer) s_empty_answer = calloc(1, ANSWER_SIZE);
    const bool read = s_empty_answer && esp_wifi_ap_get_sta_list(&list) == ESP_OK;
    free(s_empty_answer);
    s_empty_answer = NULL;
    if (!read || list.num < 1) return 0;
    esp_netif_pair_mac_ip_t pair[ESP_WIFI_MAX_CONN_NUM] = {0};
    const int count = list.num < ESP_WIFI_MAX_CONN_NUM ? list.num : ESP_WIFI_MAX_CONN_NUM;
    for (int i = 0; i < count; i++) memcpy(pair[i].mac, list.sta[i].mac, sizeof pair[i].mac);
    if (esp_netif_dhcps_get_clients_by_mac(s_network, count, pair) == ESP_OK) {
        for (int i = 0; i < count; i++) if (pair[i].ip.addr == address) return list.sta[i].rssi;
    }
    return list.sta[0].rssi;
}

int access_point_driver_ioctl_clients(void) { return s_open ? s_clients : -1; }

esp_err_t access_point_driver_ioctl_interface(char out[ACCESS_POINT_INTERFACE_SIZE])
{
    if (!s_open) return ESP_ERR_INVALID_STATE;
    /* The IP stack gets the network some time after the start of the Wi-Fi. Before that, it gives the name of another one. */
    for (int ms = 0; !esp_netif_is_netif_up(s_network); ms += POLL_MS) {
        if (ms >= START_MS) return ESP_ERR_TIMEOUT;
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
    return esp_netif_get_netif_impl_name(s_network, out);
}
