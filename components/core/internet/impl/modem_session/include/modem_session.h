#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* All functions are for one task, and most of them wait for the modem. */

esp_err_t modem_session_init(unsigned priority, uint32_t stack_size);

/* The modem must be in command mode, as after its start. Always close the session, also after a failure. */
bool modem_session_open(void);

bool modem_session_answers(void);

bool modem_session_has_network(void);

/* Also connects again in the same session, after a connection that ended or carries no data. */
bool modem_session_connect(uint32_t timeout_ms);

bool modem_session_is_connected(void);

/* In dBm, or 0 when the modem does not know it. The connection goes on during the question. */
int modem_session_signal(void);

/* The IP bytes of all sessions since the start of the mower. Any task can call it. */
void modem_session_count(uint32_t *sent, uint32_t *received);

/* Finds the address of the host and opens a TCP connection to it. */
bool modem_session_reaches(const char *host, uint16_t port, uint32_t timeout_ms);

/* False: the modem did not go back to command mode, and needs a restart. */
bool modem_session_close(void);

#ifdef __cplusplus
}
#endif
