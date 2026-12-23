#include "sim_firmware.h"
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "../check.h"
#include "sim.h"

typedef struct { uint8_t data[SIM_IMAGE_MAX]; size_t size; esp_ota_img_states_t state; } place_t;

const char *sim_restart_file;
static struct { place_t place[2]; int selected; } s_flash = {.place = {{.state = ESP_OTA_IMG_VALID}, {.state = ESP_OTA_IMG_INVALID}}};
static int s_running;
static bool s_open;
static const esp_partition_t s_partition[2] = {{0x3F0000, "ota_0"}, {0x3F0000, "ota_1"}};

/* ESP-IDF also checks the hash inside the image. */
static bool is_good(const place_t *p) { return p->size > 0 && p->data[0] == 0xE9; }

void sim_firmware_start(void)
{
    FILE *file = fopen(sim_restart_file, "rb");
    if (!file || !fread(&s_flash, sizeof s_flash, 1, file) || !sim_nvs_read(file)) abort();
    fclose(file);
    place_t *p = &s_flash.place[s_flash.selected];
    if (p->state == ESP_OTA_IMG_PENDING_VERIFY) {
        p->state = ESP_OTA_IMG_ABORTED;
        s_flash.selected ^= 1;
    } else if (p->state == ESP_OTA_IMG_NEW) {
        p->state = ESP_OTA_IMG_PENDING_VERIFY;
    }
    s_running = s_flash.selected;
}

void sim_firmware_start_with(const uint8_t *image, size_t size)
{
    memcpy(s_flash.place[0].data, image, size);
    s_flash.place[0].size = size;
}

void sim_firmware_save(const char *path)
{
    FILE *file = path ? fopen(path, "wb") : NULL;
    if (!file) abort();
    fwrite(&s_flash, sizeof s_flash, 1, file);
    sim_nvs_write(file);
    fclose(file);
}

void (*sim_restart)(void);
void esp_restart(void)
{
    if (sim_restart) {
        CHECK(sim_power(0) == 0 && sim_power(1) == 0 && sim_power(2) == 0);
        sim_restart();
        abort();
    }
    sim_firmware_save(sim_restart_file);
    fflush(stdout);
    _Exit(SIM_RESTART);
}

static const esp_app_desc_t *describe(int place)
{
    static esp_app_desc_t d[2];
    d[place] = (esp_app_desc_t){"sim", "rmx_mower_autopilot"};
    if (s_flash.place[place].size) {
        memcpy(d[place].version, s_flash.place[place].data + 0x30, 32);
        memcpy(d[place].project_name, s_flash.place[place].data + 0x50, 32);
    }
    return &d[place];
}

const esp_app_desc_t *esp_app_get_description(void) { return describe(s_running); }
const char *sim_firmware_next(void) { return describe(s_flash.selected)->version; }
const esp_partition_t *esp_ota_get_running_partition(void) { return &s_partition[s_running]; }
const esp_partition_t *esp_ota_get_next_update_partition(const esp_partition_t *from) { return &s_partition[!s_running]; }

esp_err_t esp_ota_begin(const esp_partition_t *partition, size_t size, esp_ota_handle_t *out)
{
    if (s_flash.place[s_running].state == ESP_OTA_IMG_PENDING_VERIFY) return ESP_ERR_OTA_ROLLBACK_INVALID_STATE;
    if (s_open) return ESP_ERR_INVALID_STATE;
    sim_saving();
    s_open = true;
    s_flash.place[!s_running].size = 0;
    s_flash.place[!s_running].state = ESP_OTA_IMG_INVALID;
    return ESP_OK;
}

esp_err_t esp_ota_write(esp_ota_handle_t handle, const void *data, size_t size)
{
    place_t *p = &s_flash.place[!s_running];
    if (!s_open || p->size + size > sizeof p->data) return ESP_ERR_INVALID_SIZE;
    sim_saving();
    memcpy(p->data + p->size, data, size);
    p->size += size;
    return ESP_OK;
}

esp_err_t esp_ota_abort(esp_ota_handle_t handle)
{
    if (!s_open) return ESP_ERR_NOT_FOUND;
    s_open = false;
    return ESP_OK;
}

esp_err_t esp_ota_end(esp_ota_handle_t handle)
{
    if (esp_ota_abort(handle) != ESP_OK) return ESP_ERR_NOT_FOUND;
    return is_good(&s_flash.place[!s_running]) ? ESP_OK : ESP_ERR_OTA_VALIDATE_FAILED;
}

esp_err_t esp_ota_set_boot_partition(const esp_partition_t *partition)
{
    const int place = partition - s_partition;
    if (!is_good(&s_flash.place[place])) return ESP_ERR_OTA_VALIDATE_FAILED;
    sim_saving();
    s_flash.place[place].state = ESP_OTA_IMG_NEW;
    s_flash.selected = place;
    return ESP_OK;
}

esp_err_t esp_ota_get_state_partition(const esp_partition_t *partition, esp_ota_img_states_t *out)
{
    *out = s_flash.place[partition - s_partition].state;
    return ESP_OK;
}

esp_err_t esp_ota_mark_app_valid_cancel_rollback(void)
{
    sim_saving();
    s_flash.place[s_running].state = ESP_OTA_IMG_VALID;
    return ESP_OK;
}
