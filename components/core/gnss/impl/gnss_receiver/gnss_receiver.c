#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss.h"
#include "gnss_correction.h"
#include "gnss_gga.h"
#include "gnss_message.h"
#include "gnss_start.h"
#include "gnss_uart_driver.h"

#define TAG "gnss"
#define READ_MS 100
#define TOO_OLD_US 1000000
#define TRY_US 3000000
/* A still antenna with weak reception measured up to 0.6 m/s, but never more than 2.4 times the deviation (2026-12-23). */
#define MOVES 0.1 /* m/s */
#define MOVES_DEVIATIONS 3

/* The empty line ends a byte that the start of the UART can send. Without it, the module refuses the first command.
 * UNLOG stops what an earlier program asked for. The GGA is for the NTRIP server. */
static const char s_setup[] = "\r\nUNLOG\r\nBESTNAVA 0.1\r\nGNGGA 1\r\n";

static const gnss_position_t s_unknown = {
    .latitude = NAN, .longitude = NAN, .height = NAN, .accuracy = NAN, .correction_age = NAN, .speed = NAN, .direction = NAN};

static TaskHandle_t s_task;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next three */
static gnss_position_t s_position;
static int64_t s_position_us;
static char s_gga[GNSS_GGA_SIZE]; /* empty: none yet */

static gnss_position_t position_of(const gnss_message_t *m)
{
    static const gnss_fix_t fix[] = {GNSS_FIX_NONE, GNSS_FIX_SINGLE, GNSS_FIX_DGPS, GNSS_FIX_RTK_FLOAT, GNSS_FIX_RTK_FIXED};
    gnss_position_t p = s_unknown;
    p.answers = true;
    p.fix = fix[m->kind];
    p.satellites = m->satellites;
    if (p.fix == GNSS_FIX_NONE) return p;
    p.latitude = m->latitude;
    p.longitude = m->longitude;
    p.height = m->height;
    p.accuracy = hypot(m->latitude_deviation, m->longitude_deviation);
    if (p.fix >= GNSS_FIX_DGPS) p.correction_age = m->correction_age;
    if (m->moves_known) {
        p.speed = m->speed;
        if (m->speed >= MOVES && m->speed >= MOVES_DEVIATIONS * m->speed_deviation) p.direction = m->track;
    }
    return p;
}

static void keep_gga(const char *sentence)
{
    char gga[GNSS_GGA_SIZE];
    if (snprintf(gga, sizeof gga, "$%s\r\n", sentence) >= (int)sizeof gga) return;
    portENTER_CRITICAL(&s_lock);
    memcpy(s_gga, gga, sizeof gga);
    portEXIT_CRITICAL(&s_lock);
}

static void run(void *arg)
{
    static gnss_message_reader_t reader, sentence_reader;
    static char data[256];
    int64_t setup_us = 0;
    bool silent = false;
    unsigned readings = 0;
    while (true) {
        const int64_t now = esp_timer_get_time();
        if (!setup_us || (now - s_position_us >= TRY_US && now - setup_us >= TRY_US)) {
            if (setup_us && !silent) {
                silent = true;
                ESP_LOGW(TAG, "the module does not answer");
            }
            gnss_uart_driver_write(s_setup, sizeof s_setup - 1);
            setup_us = now;
        }
        const size_t size = gnss_uart_driver_read(data, sizeof data, READ_MS);
        for (size_t i = 0; i < size; i++) {
            const gnss_message_sentence_t sentence = gnss_message_read_sentence(&sentence_reader, data[i]);
            if (sentence == GNSS_MESSAGE_GGA) keep_gga(sentence_reader.line);
            if (sentence == GNSS_MESSAGE_START) {
                ESP_LOGW(TAG, "the module started again");
                setup_us = 0; /* the next round sends the setup */
            }
            gnss_message_t message;
            if (!gnss_message_read(&reader, data[i], &message)) continue;
            if (silent) ESP_LOGI(TAG, "the module answers again");
            silent = false;
            gnss_position_t position = position_of(&message);
            position.reading = ++readings;
            portENTER_CRITICAL(&s_lock);
            s_position = position;
            s_position_us = esp_timer_get_time();
            portEXIT_CRITICAL(&s_lock);
        }
    }
}

esp_err_t gnss_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    s_position = s_unknown;
    const esp_err_t err = gnss_uart_driver_open();
    if (err != ESP_OK) return err;
    return xTaskCreate(run, "gnss", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t gnss_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

void gnss_read(gnss_position_t *out)
{
    portENTER_CRITICAL(&s_lock);
    *out = s_position;
    const int64_t at = s_position_us;
    portEXIT_CRITICAL(&s_lock);
    if (!at || esp_timer_get_time() - at > TOO_OLD_US) *out = s_unknown;
}

esp_err_t gnss_gga_init(void) { return gnss_init(); }

bool gnss_gga_read(char out[GNSS_GGA_SIZE])
{
    portENTER_CRITICAL(&s_lock);
    memcpy(out, s_gga, GNSS_GGA_SIZE);
    portEXIT_CRITICAL(&s_lock);
    return out[0];
}

esp_err_t gnss_correction_init(void) { return gnss_init(); }

void gnss_correction_write(const uint8_t *data, size_t size) { gnss_uart_driver_write((const char *)data, size); }
