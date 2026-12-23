#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "crash_report.h"
#include "crash_report_send.h"
#include "crash_report_start.h"
#include "esp_core_dump.h"
#include "esp_log.h"
#include "esp_partition.h"
#include "psa/crypto.h"

#define PART 1024

static const char *TAG = "crash";
static const esp_partition_t *s_partition;
static crash_report_send_info_t s_info;
static atomic_bool s_exists;

static esp_err_t read_sha256(char out[65])
{
    psa_hash_operation_t hash = PSA_HASH_OPERATION_INIT;
    uint8_t *part = malloc(PART), sum[32];
    size_t length;
    esp_err_t err = part ? ESP_OK : ESP_ERR_NO_MEM;
    bool good = psa_crypto_init() == PSA_SUCCESS && psa_hash_setup(&hash, PSA_ALG_SHA_256) == PSA_SUCCESS;
    for (uint32_t at = 0; err == ESP_OK && good && at < s_info.size; at += PART) {
        const size_t size = s_info.size - at < PART ? s_info.size - at : PART;
        err = crash_report_send_read(at, part, size);
        good = psa_hash_update(&hash, part, size) == PSA_SUCCESS;
    }
    free(part);
    if (err != ESP_OK || !good || psa_hash_finish(&hash, sum, sizeof sum, &length) != PSA_SUCCESS) {
        psa_hash_abort(&hash);
        return err != ESP_OK ? err : ESP_FAIL;
    }
    for (int i = 0; i < 32; i++) sprintf(out + 2 * i, "%02x", sum[i]);
    return ESP_OK;
}

/* ESP-IDF keeps a text only for an abort and for the task watchdog. */
static void write_cause(char *out, size_t size, const esp_core_dump_summary_t *summary)
{
    static const char *const cause[] = {"Instruction address misaligned", "Instruction access fault", "Illegal instruction", "Breakpoint",
                                        "Load address misaligned", "Load access fault", "Store address misaligned", "Store access fault"};
    const uint32_t number = summary->ex_info.mcause;
    if (number < sizeof cause / sizeof *cause) snprintf(out, size, "%s at 0x%08lx", cause[number], (unsigned long)summary->exc_pc);
    else snprintf(out, size, "exception 0x%lx at 0x%08lx", (unsigned long)number, (unsigned long)summary->exc_pc);
}

static esp_err_t read_info(void)
{
    size_t address, size;
    esp_err_t err = esp_core_dump_image_get(&address, &size);
    if (err != ESP_OK) return err;
    s_info.size = size;
    err = read_sha256(s_info.sha256);
    esp_core_dump_summary_t *summary = calloc(1, sizeof *summary); /* it is larger than most stacks can hold */
    if (err == ESP_OK) err = summary ? esp_core_dump_get_summary(summary) : ESP_ERR_NO_MEM;
    if (err == ESP_OK) {
        snprintf(s_info.elf_sha256, sizeof s_info.elf_sha256, "%.*s", (int)sizeof summary->app_elf_sha256, (const char *)summary->app_elf_sha256);
        snprintf(s_info.task, sizeof s_info.task, "%.*s", (int)sizeof summary->exc_task, summary->exc_task);
        if (esp_core_dump_get_panic_reason(s_info.reason, sizeof s_info.reason) != ESP_OK) write_cause(s_info.reason, sizeof s_info.reason, summary);
        for (char *c = s_info.reason; *c; c++) if (*c < ' ' || *c > '~') *c = ' ';
    }
    free(summary);
    return err;
}

static bool is_damaged(esp_err_t err) { return err == ESP_ERR_INVALID_CRC || err == ESP_ERR_INVALID_SIZE; }

esp_err_t crash_report_start_init(void)
{
    if (s_partition) return ESP_OK;
    s_partition = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_COREDUMP, NULL);
    if (!s_partition) return ESP_ERR_NOT_FOUND;
    esp_err_t err = esp_core_dump_image_check();
    if (err == ESP_ERR_NOT_FOUND) return ESP_OK;
    if (is_damaged(err)) {
        ESP_LOGE(TAG, "the crash report is damaged. It gets deleted");
        err = esp_core_dump_image_erase();
    } else {
        if (err == ESP_OK) err = read_info();
        if (err == ESP_OK) {
            ESP_LOGW(TAG, "a crash report waits for the server. Task %s: %s", s_info.task, s_info.reason);
            atomic_store(&s_exists, true);
        }
    }
    if (err != ESP_OK) ESP_LOGE(TAG, "the crash report is not usable: %s", esp_err_to_name(err));
    return ESP_OK; /* the mower works without it */
}

static esp_err_t check(void) { return s_partition ? ESP_OK : ESP_ERR_INVALID_STATE; }
esp_err_t crash_report_init(void) { return check(); }
esp_err_t crash_report_send_init(void) { return check(); }

bool crash_report_exists(void) { return atomic_load(&s_exists); }

const crash_report_send_info_t *crash_report_send_info(void) { return crash_report_exists() ? &s_info : NULL; }

esp_err_t crash_report_send_read(uint32_t offset, void *out, size_t size) { return esp_partition_read(s_partition, offset, out, size); }

esp_err_t crash_report_send_erase(void)
{
    const esp_err_t err = esp_core_dump_image_erase();
    if (err == ESP_OK) atomic_store(&s_exists, false);
    return err;
}
