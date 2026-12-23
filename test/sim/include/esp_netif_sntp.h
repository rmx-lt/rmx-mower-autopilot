#pragma once
/* The time server answers at once, and the clock of the computer is right. */
#include <stdbool.h>
#include <stddef.h>
#include <sys/time.h>
#include "esp_err.h"
typedef struct {
    bool start, wait_for_sync;
    void (*sync_cb)(struct timeval *now);
    const char *server;
} esp_sntp_config_t;
#define ESP_NETIF_SNTP_DEFAULT_CONFIG(name) {.start = true, .wait_for_sync = true, .server = name}
#define settimeofday(now, zone) ((void)(now)) /* never the clock of the computer */
#define gettimeofday(now, zone) sim_gettimeofday(now)
int sim_gettimeofday(struct timeval *now);
esp_err_t esp_netif_sntp_init(const esp_sntp_config_t *config);
esp_err_t esp_netif_sntp_start(void);
