#include "storage_firmware.h"
#include "esp_ota_ops.h"

static const esp_partition_t *s_free;
static esp_ota_handle_t s_writing;

esp_err_t storage_firmware_init(void)
{
    s_free = esp_ota_get_next_update_partition(NULL);
    return s_free ? ESP_OK : ESP_ERR_NOT_FOUND;
}

size_t storage_firmware_size(void) { return s_free->size; }

/* Sector by sector: to erase the whole place at once takes seconds. */
esp_err_t storage_firmware_begin(void) { return esp_ota_begin(s_free, OTA_WITH_SEQUENTIAL_WRITES, &s_writing); }

esp_err_t storage_firmware_write(const void *data, size_t size) { return esp_ota_write(s_writing, data, size); }

esp_err_t storage_firmware_finish(void)
{
    const esp_err_t err = esp_ota_end(s_writing);
    return err == ESP_ERR_OTA_VALIDATE_FAILED ? ESP_ERR_INVALID_ARG : err;
}

void storage_firmware_drop(void) { esp_ota_abort(s_writing); }

esp_err_t storage_firmware_select(void) { return esp_ota_set_boot_partition(s_free); }

bool storage_firmware_is_on_trial(void)
{
    esp_ota_img_states_t state;
    return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY;
}

esp_err_t storage_firmware_confirm(void) { return esp_ota_mark_app_valid_cancel_rollback(); }
