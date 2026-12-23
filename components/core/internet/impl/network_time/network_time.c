#include <stdatomic.h>
#include <sys/time.h>
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "internet_clock.h"
#include "network_time.h"

#define SERVER "time.cloudflare.com"
#define YEAR_2026 1767225600

static const char *TAG = "time";
static bool s_ready;
static atomic_bool s_set;

static void note(struct timeval *now)
{
    if (!atomic_exchange(&s_set, true)) ESP_LOGI(TAG, "the clock is set");
}

esp_err_t network_time_init(void)
{
    if (s_ready) return ESP_OK;
    /* lwIP measures the travel time of the answer only if the clock is less than 34 years wrong. */
    struct timeval now;
    gettimeofday(&now, NULL);
    if (now.tv_sec < YEAR_2026) settimeofday(&(struct timeval){.tv_sec = YEAR_2026}, NULL);
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG(SERVER);
    config.start = false;
    config.wait_for_sync = false;
    config.sync_cb = note;
    const esp_err_t err = esp_netif_sntp_init(&config);
    s_ready = err == ESP_OK;
    return err;
}

void network_time_ask(void) { esp_netif_sntp_start(); }

esp_err_t internet_clock_init(void) { return s_ready ? ESP_OK : ESP_ERR_INVALID_STATE; }

bool internet_clock_read(double *out)
{
    if (!s_set) return false;
    struct timeval now;
    gettimeofday(&now, NULL);
    *out = now.tv_sec + now.tv_usec / 1e6;
    return true;
}
