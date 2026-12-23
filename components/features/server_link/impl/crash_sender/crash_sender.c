#include "crash_sender.h"
#include <stdlib.h>
#include <string.h>
#include "control_borrow.h"
#include "crash_message.h"
#include "crash_report_send.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "storage_boot.h"

static const char *TAG = "crash";
static crash_sender_send_t s_send;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next two */
static char *s_request, *s_done; /* the newest ones, from malloc. The server has only one request open */

esp_err_t crash_sender_init(crash_sender_send_t send)
{
    s_send = send;
    esp_err_t err = crash_report_send_init();
    if (err == ESP_OK) err = control_borrow_init();
    if (err == ESP_OK) err = storage_boot_init();
    return err;
}

static char *swap(char **place, char *text)
{
    portENTER_CRITICAL(&s_lock);
    char *old = *place;
    *place = text;
    portEXIT_CRITICAL(&s_lock);
    return old;
}

void crash_sender_take(const char *type, const char *json)
{
    char *text = strdup(json);
    if (text) free(swap(strcmp(type, "crash/done") == 0 ? &s_done : &s_request, text));
}

static bool offer(const crash_report_send_info_t *report)
{
    const crash_message_info_t info = {storage_boot_count(), report->size, report->sha256, report->elf_sha256, report->task, report->reason};
    char *text = crash_message_write_info(&info);
    const bool sent = text && s_send("crash/info", text, strlen(text));
    free(text);
    return sent;
}

static void refuse(const char *id, const char *code, const char *message)
{
    char *text = crash_message_write_error(id, code, message);
    if (text) s_send("crash/res", text, strlen(text));
    free(text);
}

/* A part that gets lost comes again: the server asks for it after 10 s. */
static bool send_part(const crash_message_request_t *request, uint32_t size)
{
    uint8_t *message = malloc(CRASH_MESSAGE_HEADER + CRASH_MESSAGE_PART);
    const size_t part = message ? crash_message_write_header(message, request, size) : 0;
    const bool good = part && crash_report_send_read(request->chunk * CRASH_MESSAGE_PART, message + CRASH_MESSAGE_HEADER, part) == ESP_OK;
    if (good) s_send("crash/chunk", message, CRASH_MESSAGE_HEADER + part);
    free(message);
    return good;
}

static void answer(const char *text, const crash_report_send_info_t *report)
{
    crash_message_request_t request;
    if (!crash_message_read_request(text, &request)) refuse(request.id, "bad_request", "not a request");
    else if (!report || strcmp(request.sha256, report->sha256) != 0) refuse(request.id, "not_found", "no such report");
    else if (request.chunk >= crash_message_count_parts(report->size)) refuse(request.id, "bad_request", "no such chunk");
    else if (!send_part(&request, report->size)) refuse(request.id, "internal", "the report is not readable");
}

/* False: somebody drives, so it must come again. */
static bool finish(const char *text, const crash_report_send_info_t *report)
{
    char sha256[65];
    if (!report || !crash_message_read_done(text, sha256) || strcmp(sha256, report->sha256) != 0) return true;
    if (!control_borrow_take()) return false;
    const esp_err_t err = crash_report_send_erase();
    control_borrow_release();
    if (err == ESP_OK) ESP_LOGI(TAG, "the server has the crash report");
    else ESP_LOGE(TAG, "the crash report cannot be deleted: %s", esp_err_to_name(err));
    return true;
}

void crash_sender_run(unsigned link)
{
    static unsigned told; /* the link that has the offer */
    static char *done;
    if (told != link) {
        const crash_report_send_info_t *report = crash_report_send_info();
        if (!report || offer(report)) told = link;
    }
    char *request = swap(&s_request, NULL);
    if (request) answer(request, crash_report_send_info());
    free(request);
    char *newer = swap(&s_done, NULL);
    if (newer) {
        free(done);
        done = newer;
    }
    if (done && finish(done, crash_report_send_info())) {
        free(done);
        done = NULL;
    }
}
