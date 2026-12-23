#include "crash_message.h"
#include <stdio.h>
#include <string.h>
#include "cJSON.h"
#include "psa/crypto.h"

#define ID_LETTERS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-"
#define HEX "0123456789abcdef"
#define SHA256 32

static char *write_out(cJSON *root)
{
    char *text = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return text;
}

static void add_text(cJSON *root, const char *name, const char *text)
{
    if (text[0]) cJSON_AddStringToObject(root, name, text);
    else cJSON_AddNullToObject(root, name);
}

char *crash_message_write_info(const crash_message_info_t *info)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "boot", info->boot);
    cJSON_AddStringToObject(root, "sha256", info->sha256);
    cJSON_AddNumberToObject(root, "size", info->size);
    cJSON_AddStringToObject(root, "elf_sha256", info->elf_sha256);
    add_text(root, "task", info->task);
    add_text(root, "reason", info->reason);
    return write_out(root);
}

char *crash_message_write_error(const char *id, const char *code, const char *message)
{
    cJSON *root = cJSON_CreateObject();
    cJSON_AddStringToObject(root, "request_id", id);
    cJSON *error = cJSON_AddObjectToObject(root, "error");
    cJSON_AddStringToObject(error, "code", code);
    cJSON_AddStringToObject(error, "message", message);
    return write_out(root);
}

/* Copies a text of these letters with min to 64 of them. */
static bool copy(const cJSON *root, const char *name, const char *letters, size_t min, char out[65])
{
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, name));
    const size_t length = text ? strlen(text) : 0;
    if (!text || length < min || length > 64 || strspn(text, letters) != length) return false;
    strcpy(out, text);
    return true;
}

bool crash_message_read_request(const char *json, crash_message_request_t *out)
{
    *out = (crash_message_request_t){0};
    cJSON *root = cJSON_Parse(json);
    const cJSON *chunk = cJSON_GetObjectItemCaseSensitive(root, "chunk");
    const double number = cJSON_IsNumber(chunk) ? chunk->valuedouble : -1;
    bool good = copy(root, "request_id", ID_LETTERS, 1, out->id);
    good = copy(root, "sha256", HEX, 64, out->sha256) && good && number >= 0 && number <= UINT32_MAX;
    if (good) out->chunk = (uint32_t)number;
    good = good && out->chunk == number;
    cJSON_Delete(root);
    return good;
}

bool crash_message_read_done(const char *json, char sha256[65])
{
    cJSON *root = cJSON_Parse(json);
    const bool good = copy(root, "sha256", HEX, 64, sha256);
    cJSON_Delete(root);
    return good;
}

uint32_t crash_message_count_parts(uint32_t size) { return (size + CRASH_MESSAGE_PART - 1) / CRASH_MESSAGE_PART; }

static void put(uint8_t *out, uint32_t value, int bytes)
{
    for (int i = 0; i < bytes; i++) out[i] = value >> (8 * i);
}

size_t crash_message_write_header(uint8_t out[CRASH_MESSAGE_HEADER], const crash_message_request_t *request, uint32_t size)
{
    uint8_t id[SHA256];
    size_t length;
    if (psa_crypto_init() != PSA_SUCCESS || psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)request->id, strlen(request->id), id, sizeof id, &length) != PSA_SUCCESS) return 0;
    const uint32_t rest = size - request->chunk * CRASH_MESSAGE_PART, part = rest < CRASH_MESSAGE_PART ? rest : CRASH_MESSAGE_PART;
    memset(out, 0, CRASH_MESSAGE_HEADER);
    memcpy(out, "RMFW\x01\x01", 6);
    put(out + 6, CRASH_MESSAGE_HEADER, 2);
    put(out + 8, request->chunk, 4);
    put(out + 12, crash_message_count_parts(size), 4);
    put(out + 16, size, 4);
    put(out + 20, part, 2);
    memcpy(out + 24, id, 8);
    for (int i = 0; i < SHA256; i++) {
        unsigned byte;
        sscanf(request->sha256 + 2 * i, "%2x", &byte);
        out[32 + i] = byte;
    }
    return part;
}
