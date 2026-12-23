#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "control.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool up;
    uint32_t seconds;  /* since when. Only of the server */
    const char *error; /* why it is down, at most 100 characters for people, or NULL. Only of the server */
    /* The bytes of topic n since the start. False: there are less topics. NULL: not counted. Only of the server */
    bool (*count)(unsigned n, const char **topic, uint32_t *up, uint32_t *down);
    int clients;       /* on the Wi-Fi. Only of the link */
    int signal_dbm;    /* of the client, up to 10 s old. 0: not known. Only of the link */
} control_connection_t;

/* It must return at once: the motors wait for it. */
typedef void (*control_connection_read_t)(control_connection_t *out);

/* ESP_ERR_INVALID_STATE before control_start_init. */
esp_err_t control_connection_init(void);

/* Control reads it when somebody asks for the condition of the mower. */
void control_connection_watch(control_side_t side, control_connection_read_t read);

#ifdef __cplusplus
}
#endif
