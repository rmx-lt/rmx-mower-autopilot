#include "code_message.h"
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"

#define LETTERS "BCDFGHJKLMNPQRSTVWXZ"
#define BASE64URL "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
#define MAX_CODE_S 86400

static char *write_text(const char *key, const char *value)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, key, value);
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}

char *code_message_write_ask(const char *request) { return write_text("csr", request); }

char *code_message_write_collect(const char *device_code) { return write_text("device_code", device_code); }

static const char *get_text(const cJSON *root, const char *key)
{
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, key));
    return text ? text : "";
}

static int get_seconds(const cJSON *root, const char *key)
{
    const cJSON *number = cJSON_GetObjectItemCaseSensitive(root, key);
    return cJSON_IsNumber(number) && number->valuedouble >= 1 && number->valuedouble <= MAX_CODE_S ? (int)number->valuedouble : 0;
}

static bool read_code(const cJSON *root, const char *server, code_message_code_t *out)
{
    const char *device = get_text(root, "device_code"), *user = get_text(root, "user_code"), *link = get_text(root, "link");
    const size_t server_size = strlen(server);
    if (strlen(device) != sizeof out->device_code - 1 || strspn(device, BASE64URL) != sizeof out->device_code - 1) return false;
    if (strlen(user) != 9 || strspn(user, LETTERS) != 4 || user[4] != '-' || strspn(user + 5, LETTERS) != 4) return false;
    if (strlen(link) >= sizeof out->link || strncmp(link, server, server_size) != 0 || link[server_size] != '/') return false;
    if (link[server_size + strspn(link + server_size, BASE64URL "/#.?=")]) return false;
    strcpy(out->device_code, device);
    strcpy(out->user_code, user);
    strcpy(out->link, link);
    out->expires_in_s = get_seconds(root, "expires_in");
    out->interval_s = get_seconds(root, "interval");
    return out->expires_in_s && out->interval_s;
}

bool code_message_read_code(const char *json, const char *server, code_message_code_t *out)
{
    cJSON *root = cJSON_Parse(json);
    const bool good = read_code(root, server, out);
    cJSON_Delete(root);
    return good;
}

/* Takes the text out of the JSON, so that no copy of the key stays. */
static char *take_text(cJSON *root, const char *key)
{
    cJSON *item = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!cJSON_IsString(item) || !item->valuestring[0]) return NULL;
    char *text = item->valuestring;
    item->valuestring = NULL;
    return text;
}

bool code_message_read_certificates(const char *json, code_message_certificates_t *out)
{
    cJSON *root = cJSON_Parse(json);
    *out = (code_message_certificates_t){take_text(root, "name"), take_text(root, "login_cert"), take_text(root, "link_cert")};
    cJSON_Delete(root);
    return out->name && out->login && out->link;
}

void code_message_free(code_message_certificates_t *c)
{
    for (volatile char *k = c->link; k && *k; k++) *k = 0;
    free(c->name);
    free(c->login);
    free(c->link);
    *c = (code_message_certificates_t){0};
}
