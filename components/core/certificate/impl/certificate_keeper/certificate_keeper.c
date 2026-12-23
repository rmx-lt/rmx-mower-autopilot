#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bootloader_random.h"
#include "certificate.h"
#include "certificate_check.h"
#include "certificate_edit.h"
#include "certificate_login.h"
#include "certificate_name.h"
#include "certificate_new.h"
#include "certificate_request.h"
#include "certificate_text.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "storage_certificate.h"
#include "storage_identity.h"

static const char *TAG = "certificate";
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next three */
static certificate_check_t s_now; /* of the link. All zero: none is stored */
static uint32_t s_login_until; /* 0: none is stored */
static unsigned s_logins;
static bool s_ready;

_Static_assert(sizeof s_now.name == CERTIFICATE_NAME_SIZE, "the name is copied whole");
_Static_assert(sizeof s_now.name == CERTIFICATE_LOGIN_NAME_SIZE, "the name is copied whole");

static void wipe(char *text)
{
    for (volatile char *c = text; c && *c; c++) *c = 0;
    free(text);
}

static void use_link(const certificate_check_t *certificate)
{
    portENTER_CRITICAL(&s_lock);
    s_now = *certificate;
    portEXIT_CRITICAL(&s_lock);
    ESP_LOGI(TAG, "the certificate is for %s", certificate->name);
}

static void use_login(const certificate_check_t *certificate)
{
    portENTER_CRITICAL(&s_lock);
    s_login_until = certificate->until;
    s_logins++;
    portEXIT_CRITICAL(&s_lock);
}

/* The key must be random, and on this chip only the ADC makes random numbers. The battery needs the ADC, so this comes before it. */
static esp_err_t make_key(void)
{
    bootloader_random_enable();
    char *key = certificate_request_make_key();
    bootloader_random_disable();
    const esp_err_t err = key ? storage_identity_set_key(key) : ESP_ERR_NO_MEM;
    wipe(key);
    return err;
}

static void read_login(void)
{
    char *key = storage_identity_get_key(), *login = storage_identity_get_login();
    certificate_check_t stored;
    const char *wrong = key && login && *login ? certificate_check_read_login(login, key, NULL, &stored) : NULL;
    if (wrong) ESP_LOGE(TAG, "the stored login certificate is not usable: %s", wrong);
    else if (key && login && *login) use_login(&stored);
    wipe(key);
    free(login);
}

esp_err_t certificate_init(void)
{
    if (s_ready) return ESP_OK;
    esp_err_t err = storage_certificate_init();
    if (err == ESP_OK) err = storage_identity_init();
    if (err != ESP_OK) return err;
    char *key = storage_identity_get_key();
    if (!key) err = make_key();
    wipe(key);
    if (err != ESP_OK) return err;
    read_login();
    char *text = storage_certificate_get();
    if (text) {
        certificate_check_t stored;
        const char *wrong = certificate_check_read(text, NULL, &stored);
        if (wrong) ESP_LOGE(TAG, "the stored certificate is not usable: %s", wrong);
        else use_link(&stored);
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

esp_err_t certificate_login_init(void) { return certificate_init(); }

uint32_t certificate_login_until(void)
{
    portENTER_CRITICAL(&s_lock);
    const uint32_t until = s_login_until;
    portEXIT_CRITICAL(&s_lock);
    return until;
}

unsigned certificate_login_count(void)
{
    portENTER_CRITICAL(&s_lock);
    const unsigned count = s_logins;
    portEXIT_CRITICAL(&s_lock);
    return count;
}

bool certificate_login_read(certificate_login_t *out)
{
    certificate_check_t stored;
    *out = (certificate_login_t){.certificate = storage_identity_get_login(), .key = storage_identity_get_key()};
    if (out->certificate && out->key && !certificate_check_read_login(out->certificate, out->key, NULL, &stored)) {
        memcpy(out->name, stored.name, sizeof out->name);
        return true;
    }
    certificate_login_free(out);
    return false;
}

void certificate_login_free(certificate_login_t *login)
{
    wipe(login->key);
    free(login->certificate);
    *login = (certificate_login_t){0};
}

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

esp_err_t certificate_edit_save(certificate_edit_t *edit, const char **why)
{
    char name[CERTIFICATE_NAME_SIZE];
    certificate_name_read(name);
    certificate_check_t new;
    *why = edit->text ? certificate_check_read(edit->text, name, &new) : "It is empty";
    esp_err_t err = *why ? ESP_ERR_INVALID_ARG : storage_certificate_set(edit->text);
    if (err == ESP_OK) use_link(&new);
    else if (!*why) *why = "The certificate cannot be stored";
    certificate_edit_drop(edit);
    return err;
}

esp_err_t certificate_new_init(void) { return certificate_init(); }

bool certificate_new_needed(uint32_t now)
{
    portENTER_CRITICAL(&s_lock);
    const uint32_t link = s_now.until, login = s_login_until;
    portEXIT_CRITICAL(&s_lock);
    return link <= now || login <= now;
}

char *certificate_new_request(void)
{
    char *key = storage_identity_get_key();
    char *request = key ? certificate_request_write(key) : NULL;
    wipe(key);
    return request;
}

const char *certificate_new_save(const char *name, const char *login, const char *link, uint32_t now)
{
    if (strlen(login) > STORAGE_LOGIN_MAX || strlen(link) > STORAGE_CERTIFICATE_MAX) return "A certificate is too long";
    certificate_check_t new_login, new_link;
    char *key = storage_identity_get_key();
    const char *wrong = key ? certificate_check_read_login(login, key, name, &new_login) : "The key of the mower is not readable";
    wipe(key);
    if (wrong) return wrong;
    char host[CERTIFICATE_NAME_SIZE];
    snprintf(host, sizeof host, "%s" CERTIFICATE_CHECK_DOMAIN, name);
    wrong = certificate_check_read(link, host, &new_link);
    if (wrong) return wrong;
    if (new_login.until <= now || new_link.until <= now) return "A certificate ended";
    if (storage_identity_set(login, link) != ESP_OK) return "The certificates cannot be stored";
    use_login(&new_login);
    use_link(&new_link);
    return NULL;
}
