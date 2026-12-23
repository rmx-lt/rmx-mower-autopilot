#include "firmware_file.h"
#include <stdio.h>
#include <string.h>
#include "cJSON.h"

#define HEADER 64
/* Of an image of ESP-IDF: the header, the first segment header, then esp_app_desc_t */
#define IMAGE_MAGIC 0xE9
#define APP 32
#define APP_MAGIC 0xABCD5432
#define APP_VERSION (APP + 16)
#define APP_PROJECT (APP + 48)
#define APP_END (APP + 256)
#define NAME 32

static uint32_t number16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t number32(const uint8_t *p) { return number16(p) | number16(p + 2) << 16; }

void firmware_file_write_request(char *out, size_t size, const char *id, const char *file, uint32_t number)
{
    snprintf(out, size, "{\"request_id\":\"%s\",\"file\":\"%s\",\"chunk\":%u}", id, file, (unsigned)number);
}

bool firmware_file_read_part(const uint8_t *m, size_t size, const char *id, firmware_file_part_t *out)
{
    static const uint8_t start[] = {'R', 'M', 'F', 'W', 1, 1, HEADER, 0};
    uint8_t hash[32];
    size_t length;
    if (size < HEADER || memcmp(m, start, sizeof start) != 0 || number16(m + 22) != 0 || number16(m + 20) != size - HEADER) return false;
    if (psa_hash_compute(PSA_ALG_SHA_256, (const uint8_t *)id, strlen(id), hash, sizeof hash, &length) != PSA_SUCCESS) return false;
    if (memcmp(m + 24, hash, 8) != 0) return false;
    *out = (firmware_file_part_t){number32(m + 8), number32(m + 12), number32(m + 16), m + 32, m + HEADER, size - HEADER};
    return true;
}

bool firmware_file_read_error(const char *json, const char *id)
{
    cJSON *root = cJSON_Parse(json);
    const char *of = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "request_id"));
    const cJSON *error = cJSON_GetObjectItemCaseSensitive(root, "error");
    const char *code = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(error, "code"));
    const bool refused = of && strcmp(of, id) == 0 && cJSON_IsObject(error) && !(code && strcmp(code, "internal") == 0);
    cJSON_Delete(root);
    return refused;
}

bool firmware_file_is_version(const firmware_file_part_t *first, const char *project, const char *version)
{
    const uint8_t *d = first->data;
    return first->length >= APP_END && d[0] == IMAGE_MAGIC && number32(d + APP) == APP_MAGIC &&
           strncmp((const char *)d + APP_PROJECT, project, NAME) == 0 && strncmp((const char *)d + APP_VERSION, version, NAME) == 0;
}

static bool sum_so_far(const psa_hash_operation_t *sum, uint8_t out[32])
{
    psa_hash_operation_t copy = psa_hash_operation_init();
    size_t length;
    const bool good = psa_hash_clone(sum, &copy) == PSA_SUCCESS && psa_hash_finish(&copy, out, 32, &length) == PSA_SUCCESS;
    psa_hash_abort(&copy);
    return good;
}

bool firmware_file_add(firmware_file_t *f, const firmware_file_part_t *part)
{
    if (f->next == 0) {
        f->count = part->count;
        f->size = part->size;
        memcpy(f->hash, part->hash, sizeof f->hash);
        f->sum = psa_hash_operation_init();
        if (psa_hash_setup(&f->sum, PSA_ALG_SHA_256) != PSA_SUCCESS) return false;
    }
    if (part->number != f->next || part->count != f->count || part->size != f->size || memcmp(part->hash, f->hash, sizeof f->hash) != 0) return false;
    if (f->size == 0 || f->count != (f->size - 1) / FIRMWARE_FILE_PART + 1 || f->next >= f->count) return false;
    const uint32_t left = f->size - f->next * FIRMWARE_FILE_PART;
    if (part->length != (left < FIRMWARE_FILE_PART ? left : FIRMWARE_FILE_PART)) return false;
    if (f->next == f->count - 1 && !sum_so_far(&f->sum, f->signed_hash)) return false;
    f->next++;
    return psa_hash_update(&f->sum, part->data, part->length) == PSA_SUCCESS;
}

bool firmware_file_is_whole(const firmware_file_t *f) { return f->next > 0 && f->next == f->count; }

bool firmware_file_finish(firmware_file_t *f)
{
    const bool good = firmware_file_is_whole(f) && psa_hash_verify(&f->sum, f->hash, sizeof f->hash) == PSA_SUCCESS;
    psa_hash_abort(&f->sum);
    return good;
}
