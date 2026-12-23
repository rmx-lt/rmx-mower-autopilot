#include <stdint.h>
#include "connection_memory.h"
#include "connection_memory_login.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"

/* For the rest of the mower: 25 KB that a phone does not confirm, 17 KB of received data that waits, and short texts.
 * The driver of the Wi-Fi chip restarts the mower when it gets no memory. */
#define RESERVE 45000

/* The most that each one takes while it opens. The one of the login is an estimate: 48 KB for the encryption, 12 KB for the stack
 * of esp-mqtt, 6 KB for its buffers, 2 KB for the certificate and the client. The others were measured. */
static const uint32_t s_size[CONNECTION_MEMORY_KINDS] = {
    [CONNECTION_MEMORY_LOGIN] = 68000,
    [CONNECTION_MEMORY_LINK] = 35000,
    [CONNECTION_MEMORY_REQUEST] = 50000,
};

static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED; /* the next two */
static bool s_starts[CONNECTION_MEMORY_KINDS];
static bool s_login_wanted;

esp_err_t connection_memory_init(void) { return ESP_OK; }

esp_err_t connection_memory_login_init(void) { return ESP_OK; }

/* One that starts counts with its whole size until its end, also when it has a part already. So the result is never too high. */
bool connection_memory_take(connection_memory_kind_t kind)
{
    portENTER_CRITICAL(&s_lock);
    uint32_t needed = s_size[kind] + RESERVE;
    for (int i = 0; i < CONNECTION_MEMORY_KINDS; i++) {
        const bool waits = i == CONNECTION_MEMORY_LOGIN && kind == CONNECTION_MEMORY_LINK && s_login_wanted;
        if (i != (int)kind && (s_starts[i] || waits)) needed += s_size[i];
    }
    const bool fits = !s_starts[kind] && esp_get_free_heap_size() >= needed;
    if (fits) s_starts[kind] = true;
    portEXIT_CRITICAL(&s_lock);
    return fits;
}

void connection_memory_release(connection_memory_kind_t kind)
{
    portENTER_CRITICAL(&s_lock);
    s_starts[kind] = false;
    portEXIT_CRITICAL(&s_lock);
}

void connection_memory_login_want(bool wanted)
{
    portENTER_CRITICAL(&s_lock);
    s_login_wanted = wanted;
    portEXIT_CRITICAL(&s_lock);
}
