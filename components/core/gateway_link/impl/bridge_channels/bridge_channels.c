#include <stdatomic.h>
#include <string.h>
#include "bridge_frame.h"
#include "bridge_uart_driver.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/stream_buffer.h"
#include "freertos/task.h"
#include "gateway_link_data.h"
#include "gateway_link_power.h"
#include "gateway_link_power_key.h"
#include "gateway_link_radio.h"
#include "gateway_link_radio_state.h"
#include "gateway_link_start.h"
#include "gateway_link_version.h"

#define MODEM_BUFFER 4096
#define TRIES 3
#define TRY_US 1000000
#define REPORT_US 1000000
#define QUIET_US 10000000

_Static_assert(GATEWAY_LINK_VERSION_SIZE == BRIDGE_FRAME_VERSION + 1, "the text and its end");

/* wiki Mower-Protocol, Control channel */
enum { STARTED = 0x01, STATUS_GET = 0x02, STATUS = 0x03, PIN_SET = 0x04, PWRKEY_PULSE = 0x05, PAUSE = 0x07, RESUME = 0x08, VERSION_GET = 0x09, VERSION = 0x0A };
#define PIN_FLIGHT 2

static const char *TAG = "gateway";
static TaskHandle_t s_task;
static SemaphoreHandle_t s_wire; /* one frame at a time */
static StreamBufferHandle_t s_modem;
static atomic_bool s_paused, s_wanted, s_radio = true;
static _Atomic gateway_link_power_t s_power;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static char s_version[GATEWAY_LINK_VERSION_SIZE];

/* Of the task */
static bridge_frame_reader_t s_reader;
static bool s_asking;
static int s_tries;
static int64_t s_ask_at, s_report_at, s_heard_us, s_check_at;
static bool s_told; /* that nobody answers */
static unsigned s_damaged, s_lost;

/* False: paused. A message to the gateway board is never paused, and waits for one frame of the modem at most. */
static bool send(bridge_frame_channel_t channel, const void *payload, size_t size)
{
    uint8_t wire[BRIDGE_FRAME_WIRE];
    const size_t length = bridge_frame_write(channel, payload, size, wire);
    xSemaphoreTake(s_wire, portMAX_DELAY);
    const bool free = channel == BRIDGE_FRAME_CONTROL || !s_paused;
    if (free) bridge_uart_driver_write(wire, length);
    xSemaphoreGive(s_wire);
    return free;
}

static void set_version(const uint8_t *text, size_t size)
{
    portENTER_CRITICAL(&s_lock);
    memcpy(s_version, text, size);
    s_version[size] = 0;
    portEXIT_CRITICAL(&s_lock);
}

static void start_asking(void)
{
    s_asking = true;
    s_tries = 0;
    s_ask_at = esp_timer_get_time();
}

static void forget(void)
{
    set_version((const uint8_t *)"", 0);
    s_power = GATEWAY_LINK_POWER_UNKNOWN;
}

static void ask(int64_t now)
{
    if (!s_asking || now < s_ask_at) return;
    if (s_tries == TRIES) {
        s_asking = false;
        if (!s_told) ESP_LOGW(TAG, "%s", s_power == GATEWAY_LINK_POWER_UNKNOWN ? "no answer" : "firmware unknown: it does not answer the question");
        s_told = true;
        return;
    }
    s_tries++;
    s_ask_at = now + TRY_US;
    if (s_power == GATEWAY_LINK_POWER_UNKNOWN) send(BRIDGE_FRAME_CONTROL, (const uint8_t[]){STATUS_GET}, 1);
    if (!s_version[0]) send(BRIDGE_FRAME_CONTROL, (const uint8_t[]){VERSION_GET}, 1);
}

/* A gateway board without power sends nothing. After some quiet seconds, one question shows if it is still there. */
static void check(int64_t now)
{
    if (s_asking || now < s_heard_us + QUIET_US || now < s_check_at) return;
    s_check_at = now + TRY_US;
    if (now < s_heard_us + QUIET_US + TRIES * TRY_US) {
        send(BRIDGE_FRAME_CONTROL, (const uint8_t[]){STATUS_GET}, 1);
        return;
    }
    s_heard_us = now;
    forget();
    start_asking();
}

static void obey(const uint8_t *message, size_t size)
{
    const uint8_t *body = message + 1;
    size--;
    switch (message[0]) {
    case STARTED:
        if (size != 0) return;
        ESP_LOGI(TAG, "the gateway board started");
        s_paused = false;
        s_radio = true;
        s_told = false;
        forget();
        start_asking();
        break;
    case STATUS:
        if (size != 1) return;
        if (s_power == GATEWAY_LINK_POWER_UNKNOWN && !s_asking) start_asking(); /* it is back, maybe with new firmware */
        s_power = body[0] & 1 ? GATEWAY_LINK_POWER_ON : GATEWAY_LINK_POWER_OFF;
        break;
    case PAUSE:
        if (size == 0) s_paused = true;
        break;
    case RESUME:
        if (size == 0) s_paused = false;
        break;
    case VERSION:
        if (!bridge_frame_is_version(body, size)) return;
        set_version(body, size);
        ESP_LOGI(TAG, "firmware %s", s_version);
        break;
    }
    if (s_version[0] && s_power != GATEWAY_LINK_POWER_UNKNOWN) s_asking = s_told = false;
}

static void take(const bridge_frame_t *frame)
{
    s_heard_us = esp_timer_get_time();
    if (frame->channel == BRIDGE_FRAME_CONTROL) obey(frame->payload, frame->size);
    else if (s_wanted) s_lost += frame->size - xStreamBufferSend(s_modem, frame->payload, frame->size, 0);
}

static void report(int64_t now)
{
    if ((!s_damaged && !s_lost) || now < s_report_at) return;
    ESP_LOGW(TAG, "%u damaged frames, %u bytes of the modem came too fast for their reader", s_damaged, s_lost);
    s_damaged = s_lost = 0;
    s_report_at = now + REPORT_US;
}

static void run(void *arg)
{
    static uint8_t data[256];
    bridge_uart_driver_write((const uint8_t[]){0}, 1); /* ends a byte that the start of the UART can send */
    start_asking();
    for (;;) {
        const int64_t now = esp_timer_get_time();
        ask(now);
        check(now);
        report(now);
        const size_t size = bridge_uart_driver_read(data, sizeof data, 100);
        for (size_t i = 0; i < size; i++) {
            bridge_frame_t frame;
            const bridge_frame_result_t result = bridge_frame_read(&s_reader, data[i], &frame);
            if (result == BRIDGE_FRAME_WHOLE) take(&frame);
            else if (result == BRIDGE_FRAME_DAMAGED) s_damaged++;
        }
    }
}

esp_err_t gateway_link_start_init(unsigned priority, uint32_t stack_size)
{
    if (s_task) return ESP_OK;
    if (!s_wire) s_wire = xSemaphoreCreateMutex();
    if (!s_modem) s_modem = xStreamBufferCreate(MODEM_BUFFER, 1);
    if (!s_wire || !s_modem) return ESP_ERR_NO_MEM;
    const esp_err_t err = bridge_uart_driver_open();
    if (err != ESP_OK) return err;
    return xTaskCreate(run, "gateway", stack_size, NULL, priority, &s_task) == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

esp_err_t gateway_link_version_init(void) { return s_task ? ESP_OK : ESP_ERR_INVALID_STATE; }

bool gateway_link_version_read(char out[GATEWAY_LINK_VERSION_SIZE])
{
    portENTER_CRITICAL(&s_lock);
    memcpy(out, s_version, sizeof s_version);
    portEXIT_CRITICAL(&s_lock);
    return out[0];
}

esp_err_t gateway_link_power_init(void) { return gateway_link_version_init(); }

gateway_link_power_t gateway_link_power_read(void) { return s_power; }

esp_err_t gateway_link_power_key_init(void) { return gateway_link_version_init(); }

void gateway_link_power_key_press(uint16_t ms)
{
    send(BRIDGE_FRAME_CONTROL, (const uint8_t[]){PWRKEY_PULSE, ms & 0xFF, ms >> 8}, 3);
}

esp_err_t gateway_link_radio_init(void) { return gateway_link_version_init(); }

void gateway_link_radio_set(bool on)
{
    s_radio = on;
    send(BRIDGE_FRAME_CONTROL, (const uint8_t[]){PIN_SET, PIN_FLIGHT, on}, 3);
}

esp_err_t gateway_link_radio_state_init(void) { return gateway_link_version_init(); }

bool gateway_link_radio_state_read(void) { return s_radio; }

esp_err_t gateway_link_data_init(void) { return gateway_link_version_init(); }

void gateway_link_data_start(void)
{
    xStreamBufferReset(s_modem);
    s_wanted = true;
}

void gateway_link_data_stop(void) { s_wanted = false; }

size_t gateway_link_data_read(void *out, size_t size, uint32_t timeout_ms)
{
    return xStreamBufferReceive(s_modem, out, size, pdMS_TO_TICKS(timeout_ms));
}

size_t gateway_link_data_write(const void *data, size_t size, uint32_t timeout_ms)
{
    const uint8_t *from = data;
    const TickType_t start = xTaskGetTickCount();
    size_t sent = 0;
    while (sent < size) {
        const size_t part = size - sent < BRIDGE_FRAME_PAYLOAD ? size - sent : BRIDGE_FRAME_PAYLOAD;
        if (send(BRIDGE_FRAME_MODEM, from + sent, part)) sent += part;
        else if (xTaskGetTickCount() - start >= pdMS_TO_TICKS(timeout_ms)) break;
        else vTaskDelay(1);
    }
    return sent;
}
