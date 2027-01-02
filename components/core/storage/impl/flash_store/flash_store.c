#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "esp_partition.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "storage_boot.h"
#include "storage_caster.h"
#include "storage_caster_edit.h"
#include "storage_certificate.h"
#include "storage_edit.h"
#include "storage_fill.h"
#include "storage_identity.h"
#include "storage_list.h"
#include "storage_log.h"
#include "storage_password.h"
#include "storage_password_edit.h"
#include "storage_settings.h"
#include "storage_update.h"

#define SECTOR 4096
#define PASSWORD_KEY "wifi_password"
#define PASSWORD_MIN 12
#define BOOT_KEY "boot"
#define UPDATE_KEY "update"
#define CASTER_KEY "caster"
#define OLD_CERTIFICATE_KEY "certificate" /* of the link, from firmware without the partition of the identity */
#define IDENTITY "identity"
#define IDENTITY_KEY "key"
#define CERTIFICATES_KEY "certificates" /* one blob, so that both change together: the login certificate, a zero, the one of the link */

/* Names are NVS keys: at most 15 characters. */
static const storage_list_item_t s_table[SETTING_COUNT] = {
    [SETTING_BUS_KHZ] = {"bus_khz", 100, 400, 100},
    [SETTING_ROUNDS_PER_S] = {"rounds_per_s", 20, 100, 50},
    [SETTING_BUS_SILENCE] = {"bus_silence_s", 0, 1, 1},
    [SETTING_BATTERY_SCALE] = {"battery_scale", 4, 6, 5},
    [SETTING_WHEEL_RATIO] = {"wheel_ratio", 1, 500, 66},
    [SETTING_FULL_LEFT] = {"full_left", 5, 200, 98},
    [SETTING_FULL_RIGHT] = {"full_right", 5, 200, 140},
    [SETTING_BACK_LEFT] = {"back_left", 5, 200, 120},
    [SETTING_BACK_RIGHT] = {"back_right", 5, 200, 107},
    [SETTING_FULL_BLADE] = {"full_blade", 5, 200, 54},
    [SETTING_DEADBAND_LEFT] = {"dead_left", 0, 50, 5},
    [SETTING_DEADBAND_RIGHT] = {"dead_right", 0, 50, 8},
    [SETTING_DEADBAND_BLADE] = {"dead_blade", 0, 50, 5},
    [SETTING_KP] = {"kp", 0, 10, 0.3f},
    [SETTING_KI] = {"ki", 0, 50, 1.5f},
    [SETTING_BLADE_KP] = {"blade_kp", 0, 10, 3},
    [SETTING_BLADE_KI] = {"blade_ki", 0, 50, 5},
    [SETTING_WHEEL_RAMP] = {"wheel_ramp", 10, 2000, 150},
    [SETTING_BLADE_RAMP] = {"blade_ramp", 10, 2000, 100},
    [SETTING_STALL_DUTY] = {"stall_duty", 5, 100, 30},
    [SETTING_STALL_TIME] = {"stall_time", 0.1f, 10, 0.7f},
    [SETTING_LONG_RUN] = {"long_run", 1, 200, 60},
    [SETTING_BUTTON_SEQUENCE] = {"button_seq", 0, 50, 50}, /* none: a serial terminal can pull the button's pin low */
    [SETTING_LIMIT_MAX] = {"limit_max", 0, 1000, 1.0f},
    [SETTING_LIMIT_TRANSIT] = {"limit_transit", 0, 1000, 0.8f},
    [SETTING_LIMIT_EDGE] = {"limit_edge", 0, 1000, 0.3f},
    [SETTING_LIMIT_FILL] = {"limit_fill", 0, 1000, 0.5f},
    [SETTING_LIMIT_MANUAL] = {"limit_manual", 0, 1000, 0.8f},
};

static float s_value[SETTING_COUNT];
static nvs_handle_t s_nvs, s_identity;
static uint32_t s_boot;
static const esp_partition_t *s_log;

static bool in_range(storage_setting_t id, float v)
{
    return isfinite(v) && v >= s_table[id].min && v <= s_table[id].max;
}

static esp_err_t open_partition(const char *partition, const char *space, nvs_handle_t *out)
{
    esp_err_t err = nvs_flash_init_partition(partition);
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        err = nvs_flash_erase_partition(partition);
        if (err == ESP_OK) err = nvs_flash_init_partition(partition);
    }
    return err == ESP_OK ? nvs_open_from_partition(partition, space, NVS_READWRITE, out) : err;
}

esp_err_t storage_settings_init(void)
{
    if (s_log) return ESP_OK;
    esp_err_t err = open_partition("nvs", "settings", &s_nvs);
    if (err == ESP_OK) err = open_partition(IDENTITY, IDENTITY, &s_identity);
    if (err != ESP_OK) return err;
    for (int i = 0; i < SETTING_COUNT; i++) {
        float v;
        uint32_t bits;
        bool found = nvs_get_u32(s_nvs, s_table[i].name, &bits) == ESP_OK;
        if (found) memcpy(&v, &bits, sizeof v);
        s_value[i] = found && in_range(i, v) ? v : s_table[i].initial;
    }
    nvs_get_u32(s_nvs, BOOT_KEY, &s_boot);
    err = nvs_set_u32(s_nvs, BOOT_KEY, ++s_boot);
    if (err == ESP_OK) err = nvs_commit(s_nvs);
    if (err != ESP_OK) return err;
    s_log = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, 0x40, "test_log");
    return s_log ? ESP_OK : ESP_ERR_NOT_FOUND;
}

float storage_settings_get(storage_setting_t id) { return s_value[id]; }

esp_err_t storage_edit_init(void) { return storage_settings_init(); }

esp_err_t storage_edit_set(storage_setting_t id, float value)
{
    if (id >= SETTING_COUNT || !in_range(id, value)) return ESP_ERR_INVALID_ARG;
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    esp_err_t err = nvs_set_u32(s_nvs, s_table[id].name, bits);
    if (err == ESP_OK) err = nvs_commit(s_nvs);
    if (err == ESP_OK) s_value[id] = value;
    return err;
}

esp_err_t storage_list_init(void) { return storage_settings_init(); }

storage_list_item_t storage_list_item(storage_setting_t id) { return s_table[id]; }

esp_err_t storage_log_init(void) { return storage_settings_init(); }

esp_err_t storage_log_save(const void *head, size_t head_size, const void *body, size_t body_size)
{
    size_t size = (head_size + body_size + SECTOR - 1) / SECTOR * SECTOR;
    if (size > s_log->size) return ESP_ERR_INVALID_SIZE;
    esp_err_t err = esp_partition_erase_range(s_log, 0, size);
    if (err == ESP_OK && body_size) err = esp_partition_write(s_log, head_size, body, body_size);
    /* The head goes last: without it, a record that lost power halfway is not valid. */
    if (err == ESP_OK) err = esp_partition_write(s_log, 0, head, head_size);
    return err;
}

esp_err_t storage_log_load(size_t offset, void *out, size_t size) { return esp_partition_read(s_log, offset, out, size); }

esp_err_t storage_password_init(void) { return storage_settings_init(); }

esp_err_t storage_password_get(char out[STORAGE_PASSWORD_SIZE])
{
    size_t size = STORAGE_PASSWORD_SIZE;
    const esp_err_t err = nvs_get_str(s_nvs, PASSWORD_KEY, out, &size);
    return err == ESP_ERR_NVS_NOT_FOUND ? ESP_ERR_NOT_FOUND : err;
}

esp_err_t storage_password_edit_init(void) { return storage_settings_init(); }

esp_err_t storage_password_edit_set(const char *password)
{
    const size_t length = strlen(password);
    if (length < PASSWORD_MIN || length >= STORAGE_PASSWORD_SIZE) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < length; i++) {
        if (password[i] < ' ' || password[i] > '~') return ESP_ERR_INVALID_ARG;
    }
    const esp_err_t err = nvs_set_str(s_nvs, PASSWORD_KEY, password);
    return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

static unsigned s_casters;

unsigned storage_caster_count(void) { return s_casters; }

esp_err_t storage_caster_init(void) { return storage_settings_init(); }

bool storage_caster_get(storage_caster_t *out)
{
    size_t size = sizeof *out;
    return nvs_get_blob(s_nvs, CASTER_KEY, out, &size) == ESP_OK && size == sizeof *out;
}

esp_err_t storage_caster_edit_init(void) { return storage_settings_init(); }

esp_err_t storage_caster_edit_set(const char *host, unsigned port, const char *mountpoint, const char *user, const char *password)
{
    storage_caster_t both[2] = {0}; /* the old one and the new one */
    const char *const text[] = {host, mountpoint, user, password};
    char *const to[] = {both[1].host, both[1].mountpoint, both[1].user, both[1].password};
    esp_err_t err = ESP_OK;
    for (int i = 0; i < 4; i++) {
        if (strlen(text[i]) < STORAGE_CASTER_TEXT) strcpy(to[i], text[i]);
        else err = ESP_ERR_INVALID_ARG;
    }
    both[1].port = port;
    if (err == ESP_OK && !(storage_caster_get(&both[0]) && memcmp(&both[0], &both[1], sizeof both[0]) == 0)) {
        err = nvs_set_blob(s_nvs, CASTER_KEY, &both[1], sizeof both[1]);
        if (err == ESP_OK) err = nvs_commit(s_nvs);
        s_casters++;
    }
    for (size_t i = 0; i < sizeof both; i++) ((volatile char *)both)[i] = 0;
    return err;
}

esp_err_t storage_caster_edit_clear(void)
{
    const esp_err_t err = nvs_erase_key(s_nvs, CASTER_KEY);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    s_casters++;
    return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

esp_err_t storage_certificate_init(void) { return storage_settings_init(); }

static char *get_blob(nvs_handle_t nvs, const char *key)
{
    size_t size = 0;
    if (nvs_get_blob(nvs, key, NULL, &size) != ESP_OK) return NULL;
    char *data = calloc(1, size + 1);
    if (data && nvs_get_blob(nvs, key, data, &size) == ESP_OK) return data;
    free(data);
    return NULL;
}

/* A blob: a string of NVS has at most 4000 bytes. NVS removes the old one only after the new one is whole. */
static esp_err_t set_blob(const char *key, const void *data, size_t size)
{
    const esp_err_t err = nvs_set_blob(s_identity, key, data, size);
    return err == ESP_OK ? nvs_commit(s_identity) : err;
}

char *storage_certificate_get(void)
{
    char *both = get_blob(s_identity, CERTIFICATES_KEY);
    if (!both) return get_blob(s_nvs, OLD_CERTIFICATE_KEY);
    char *link = both + strlen(both) + 1;
    const size_t size = strlen(link) + 1;
    memmove(both, link, size);
    for (volatile char *c = both + size; c < link + size; c++) *c = 0; /* the rest of the key */
    return both;
}

esp_err_t storage_certificate_set(const char *text)
{
    char *login = storage_identity_get_login();
    const esp_err_t err = storage_identity_set(login ? login : "", text);
    free(login);
    return err;
}

esp_err_t storage_identity_init(void) { return storage_settings_init(); }

char *storage_identity_get_key(void) { return get_blob(s_identity, IDENTITY_KEY); }

esp_err_t storage_identity_set_key(const char *key) { return set_blob(IDENTITY_KEY, key, strlen(key)); }

char *storage_identity_get_login(void) { return get_blob(s_identity, CERTIFICATES_KEY); }

esp_err_t storage_identity_set(const char *login, const char *link)
{
    const size_t login_size = strlen(login) + 1, size = login_size + strlen(link);
    char *both = malloc(size + 1);
    if (!both) return ESP_ERR_NO_MEM;
    strcpy(both, login);
    strcpy(both + login_size, link);
    const esp_err_t err = set_blob(CERTIFICATES_KEY, both, size);
    for (size_t i = 0; i < size; i++) ((volatile char *)both)[i] = 0;
    free(both);
    if (err == ESP_OK && nvs_erase_key(s_nvs, OLD_CERTIFICATE_KEY) == ESP_OK) nvs_commit(s_nvs);
    return err;
}

esp_err_t storage_update_init(void) { return storage_settings_init(); }

void storage_update_get(storage_update_t *out)
{
    size_t size = sizeof *out;
    if (nvs_get_blob(s_nvs, UPDATE_KEY, out, &size) != ESP_OK || size != sizeof *out) memset(out, 0, sizeof *out);
}

esp_err_t storage_update_set(const storage_update_t *update)
{
    const esp_err_t err = nvs_set_blob(s_nvs, UPDATE_KEY, update, sizeof *update);
    return err == ESP_OK ? nvs_commit(s_nvs) : err;
}

esp_err_t storage_boot_init(void) { return storage_settings_init(); }

uint32_t storage_boot_count(void) { return s_boot; }

esp_err_t storage_fill_init(void) { return storage_settings_init(); }

static float read_fill(const char *partition)
{
    nvs_stats_t stats;
    if (nvs_get_stats(partition, &stats) != ESP_OK || !stats.total_entries) return NAN;
    return 100.0f * stats.used_entries / stats.total_entries;
}

storage_fill_t storage_fill_read(void) { return (storage_fill_t){read_fill(NVS_DEFAULT_PART_NAME), read_fill(IDENTITY)}; }
