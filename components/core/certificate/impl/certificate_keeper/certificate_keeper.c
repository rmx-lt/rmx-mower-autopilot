#include <stdlib.h>
#include <string.h>
#include "certificate.h"
#include "certificate_check.h"
#include "certificate_edit.h"
#include "certificate_name.h"
#include "certificate_text.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "storage_certificate.h"

static const char *TAG = "certificate";
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* s_now */
static certificate_check_t s_now; /* all zero: none is stored */
static bool s_ready;

_Static_assert(sizeof s_now.name == CERTIFICATE_NAME_SIZE, "the name is copied whole");

static void wipe(char *text)
{
    for (volatile char *c = text; c && *c; c++) *c = 0;
    free(text);
}

static void use(const certificate_check_t *certificate)
{
    portENTER_CRITICAL(&s_lock);
    s_now = *certificate;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "the certificate is for %s", certificate->name);
}

esp_err_t certificate_init(void)
{
    if (s_ready) return ESP_OK;
    const esp_err_t err = storage_certificate_init();
    if (err != ESP_OK) return err;
    char *text = storage_certificate_get();
    if (text) {
        certificate_check_t stored;
        const char *wrong = certificate_check_read(text, NULL, &stored);
        if (wrong) ESP_LOGE(TAG, "the stored certificate is not usable: %s", wrong);
        else use(&stored);
    }
    wipe(text);
    s_ready = true;
    return ESP_OK;
}

uint32_t certificate_until(void)
{
    portENTER_CRITICAL(&s_lock);
    const uint32_t until = s_now.until;
    portEXIT_CRITICAL(&s_lock);
    return until;
}

esp_err_t certificate_name_init(void) { return certificate_init(); }

void certificate_name_read(char out[CERTIFICATE_NAME_SIZE])
{
    portENTER_CRITICAL(&s_lock);
    memcpy(out, s_now.name, CERTIFICATE_NAME_SIZE);
    portEXIT_CRITICAL(&s_lock);
}

esp_err_t certificate_text_init(void) { return certificate_init(); }

char *certificate_text_read(void) { return certificate_until() ? storage_certificate_get() : NULL; }

esp_err_t certificate_edit_init(void) { return certificate_init(); }

void certificate_edit_drop(certificate_edit_t *edit)
{
    wipe(edit->text);
    *edit = (certificate_edit_t){0};
}

bool certificate_edit_add(certificate_edit_t *edit, int part, int parts, const char *text)
{
    if (part == 1) {
        certificate_edit_drop(edit);
        edit->parts = parts;
        edit->text = calloc(1, STORAGE_CERTIFICATE_MAX + 1);
    }
    const size_t length = strlen(text);
    if (!edit->text || part != edit->part + 1 || parts != edit->parts || edit->size + length > STORAGE_CERTIFICATE_MAX) {
        certificate_edit_drop(edit);
        return false;
    }
    memcpy(edit->text + edit->size, text, length);
    edit->size += length;
    edit->part = part;
    return true;
}

esp_err_t certificate_edit_save(certificate_edit_t *edit, bool keep_name, const char **why)
{
    char name[CERTIFICATE_NAME_SIZE];
    certificate_name_read(name);
    certificate_check_t new;
    *why = edit->text ? certificate_check_read(edit->text, keep_name ? name : NULL, &new) : "It is empty";
    esp_err_t err = *why ? ESP_ERR_INVALID_ARG : storage_certificate_set(edit->text);
    if (err == ESP_OK) use(&new);
    else if (!*why) *why = "The certificate cannot be stored";
    certificate_edit_drop(edit);
    return err;
}
