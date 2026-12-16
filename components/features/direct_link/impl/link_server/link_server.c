#include "access_point_driver.h"
#include "direct_link.h"
#include "esp_log.h"
#include "storage_password.h"

static const char *TAG = "link";

esp_err_t direct_link_init(void)
{
    char password[STORAGE_PASSWORD_SIZE];
    esp_err_t err = storage_password_init();
    if (err == ESP_OK) err = storage_password_get(password);
    if (err == ESP_ERR_NOT_FOUND) ESP_LOGW(TAG, "no Wi-Fi network: no password is stored. Type wifi <password>");
    if (err == ESP_OK) err = access_point_driver_open("mower", password);
    return err;
}
