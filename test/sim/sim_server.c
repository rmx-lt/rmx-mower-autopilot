#include "sim_server.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../check.h"
#include "cJSON.h"
#include "certificate_request.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "mbedtls/x509_csr.h"
#include "modem_session.h"
#include "sim_gateway.h"

#define CODE_S 300 /* the real one gives 900, and this test is faster */

const char *sim_server_name, *sim_server_link = "mower", *sim_server_until = "20360101000000";
bool sim_server_other_key;
int sim_server_status, sim_server_retry_after, sim_server_lost, sim_server_asks, sim_server_collects;

static char s_code[10], s_secret[44], s_request[2049], s_first_key[256];
static int64_t s_ends;
static bool s_approved;

struct sim_http_client {
    esp_http_client_config_t config;
    bool origin, json, whole;
    char body[4096];
    int size, status;
    char *answer;
};

const char *sim_server_code(void) { return s_code; }
const char *sim_server_secret(void) { return s_secret; }

static int trust(void *context, mbedtls_x509_crt *certificate, int depth, uint32_t *flags) { return 0; }

esp_err_t esp_crt_bundle_attach(void *config)
{
    mbedtls_ssl_conf_verify(config, trust, NULL);
    return ESP_OK;
}

/* The request must be whole, and its key must always be the same one. */
static void check_request(const char *text)
{
    mbedtls_x509_csr request;
    mbedtls_x509_csr_init(&request);
    CHECK(strlen(text) <= 2048 && !strstr(text, "PRIVATE"));
    CHECK(mbedtls_x509_csr_parse(&request, (const unsigned char *)text, strlen(text) + 1) == 0);
    char key[256] = {0};
    CHECK(mbedtls_pk_write_pubkey_pem(&request.pk, (unsigned char *)key, sizeof key) == 0);
    if (!s_first_key[0]) strcpy(s_first_key, key);
    CHECK(strcmp(s_first_key, key) == 0);
    mbedtls_x509_csr_free(&request);
    strcpy(s_request, text);
}

static char *sign_login(void)
{
    static mbedtls_pk_context issuer;
    static bool ready;
    if (!ready) {
        char *key = certificate_request_make_key();
        mbedtls_pk_init(&issuer);
        CHECK(key && mbedtls_pk_parse_key(&issuer, (const unsigned char *)key, strlen(key) + 1, NULL, 0) == 0);
        free(key);
        ready = true;
    }
    mbedtls_x509_csr request;
    mbedtls_x509write_cert certificate;
    char subject[64], *text = calloc(1, 8192), *ca = read_certificate("ca");
    snprintf(subject, sizeof subject, "CN=%s", sim_server_name);
    mbedtls_x509_csr_init(&request);
    mbedtls_x509write_crt_init(&certificate);
    CHECK(mbedtls_x509_csr_parse(&request, (const unsigned char *)s_request, strlen(s_request) + 1) == 0);
    mbedtls_x509write_crt_set_subject_key(&certificate, sim_server_other_key ? &issuer : &request.pk);
    mbedtls_x509write_crt_set_issuer_key(&certificate, &issuer);
    mbedtls_x509write_crt_set_md_alg(&certificate, MBEDTLS_MD_SHA256);
    CHECK(mbedtls_x509write_crt_set_serial_raw(&certificate, (unsigned char *)"\1", 1) == 0);
    CHECK(mbedtls_x509write_crt_set_subject_name(&certificate, subject) == 0 && mbedtls_x509write_crt_set_issuer_name(&certificate, "CN=test server") == 0);
    CHECK(mbedtls_x509write_crt_set_validity(&certificate, "20200101000000", sim_server_until) == 0);
    CHECK(mbedtls_x509write_crt_pem(&certificate, (unsigned char *)text, 8192) == 0);
    strcat(text, ca);
    free(ca);
    mbedtls_x509write_crt_free(&certificate);
    mbedtls_x509_csr_free(&request);
    return text;
}

static cJSON *answer_ask(const cJSON *body)
{
    static const char letters[] = "BCDFGHJKLMNPQRSTVWXZ", secret[] = "kP3vX0c9T1mQ7yLr5uZbN8wEoH2sJdGfA6iVtRnC-_4";
    check_request(cJSON_GetStringValue(cJSON_GetObjectItem(body, "csr")));
    sim_server_asks++;
    strcpy(s_code, "WDJB-MJHT");
    s_code[0] = letters[sim_server_asks % 20]; /* each request gives a new one */
    strcpy(s_secret, secret);
    s_secret[0] = letters[sim_server_asks % 20];
    s_ends = esp_timer_get_time() + CODE_S * 1000000LL;
    s_approved = false;
    char link[64];
    snprintf(link, sizeof link, "https://app.rmx.lt/approve#%s", s_code);
    cJSON *answer = cJSON_CreateObject();
    cJSON_AddStringToObject(answer, "device_code", s_secret);
    cJSON_AddStringToObject(answer, "user_code", s_code);
    cJSON_AddStringToObject(answer, "link", link);
    cJSON_AddNumberToObject(answer, "expires_in", CODE_S);
    cJSON_AddNumberToObject(answer, "interval", 5);
    return answer;
}

static cJSON *answer_collect(const cJSON *body, int *status)
{
    const char *secret = cJSON_GetStringValue(cJSON_GetObjectItem(body, "device_code"));
    CHECK(secret);
    sim_server_collects++;
    cJSON *answer = cJSON_CreateObject();
    if (strcmp(secret, s_secret) != 0 || esp_timer_get_time() >= s_ends) {
        *status = 404;
        cJSON_AddStringToObject(answer, "code", "not_found");
        return answer;
    }
    if (!sim_server_name) {
        *status = 202;
        cJSON_AddStringToObject(answer, "state", "waiting");
        return answer;
    }
    if (!s_approved) s_ends = esp_timer_get_time() + CODE_S * 1000000LL;
    s_approved = true;
    char *login = sign_login(), *link = read_certificate(sim_server_link);
    cJSON_AddStringToObject(answer, "name", sim_server_name);
    cJSON_AddStringToObject(answer, "login_cert", login);
    cJSON_AddStringToObject(answer, "link_cert", link);
    free(login);
    free(link);
    return answer;
}

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t *config)
{
    CHECK(strncmp(config->url, "https://app.rmx.lt/", 19) == 0 && config->method == HTTP_METHOD_POST);
    CHECK(config->crt_bundle_attach == esp_crt_bundle_attach && config->disable_auto_redirect && config->timeout_ms == 15000);
    esp_http_client_handle_t client = calloc(1, sizeof *client);
    client->config = *config;
    return client;
}

esp_err_t esp_http_client_set_header(esp_http_client_handle_t client, const char *key, const char *value)
{
    client->origin |= strcmp(key, "Origin") == 0 && strcmp(value, "https://app.rmx.lt") == 0;
    client->json |= strcmp(key, "Content-Type") == 0 && strcmp(value, "application/json") == 0;
    return ESP_OK;
}

esp_err_t esp_http_client_open(esp_http_client_handle_t client, int size)
{
    CHECK(client->origin && client->json && size < (int)sizeof client->body);
    client->size = size;
    vTaskDelay(1000);
    return modem_session_is_connected() && !sim_internet_dead ? ESP_OK : ESP_FAIL;
}

int esp_http_client_write(esp_http_client_handle_t client, const char *data, int size)
{
    CHECK(size == client->size);
    memcpy(client->body, data, size);
    return size;
}

int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client)
{
    cJSON *body = cJSON_Parse(client->body), *answer;
    CHECK(body);
    client->status = 200;
    const char *path = client->config.url + strlen("https://app.rmx.lt");
    const bool ask = strcmp(path, "/api/mower-codes") == 0;
    CHECK(ask || strcmp(path, "/api/mower-codes/collect") == 0);
    if (sim_server_status) {
        client->status = sim_server_status;
        *(ask ? &sim_server_asks : &sim_server_collects) += 1;
        answer = cJSON_CreateObject();
        char seconds[12];
        snprintf(seconds, sizeof seconds, "%d", sim_server_retry_after);
        if (sim_server_retry_after) {
            client->config.event_handler(&(esp_http_client_event_t){HTTP_EVENT_ON_HEADER, client->config.user_data, "retry-after", seconds});
        }
    } else {
        answer = ask ? answer_ask(body) : answer_collect(body, &client->status);
    }
    cJSON_Delete(body);
    client->answer = cJSON_PrintUnformatted(answer);
    cJSON_Delete(answer);
    if (sim_server_lost > 0) {
        sim_server_lost--;
        vTaskDelay(client->config.timeout_ms);
        return ESP_FAIL;
    }
    vTaskDelay(200);
    return strlen(client->answer);
}

int esp_http_client_read_response(esp_http_client_handle_t client, char *out, int size)
{
    const int length = strlen(client->answer);
    client->whole = length <= size;
    memcpy(out, client->answer, client->whole ? length : size);
    return client->whole ? length : size;
}

bool esp_http_client_is_complete_data_received(esp_http_client_handle_t client) { return client->whole; }
int esp_http_client_get_status_code(esp_http_client_handle_t client) { return client->status; }

esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client)
{
    free(client->answer);
    free(client);
    return ESP_OK;
}
