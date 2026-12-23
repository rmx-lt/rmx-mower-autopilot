#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    char id[65]; /* of the command */
    char version[32];
    char file[129];
    uint32_t size; /* bytes, 0: not told */
} update_order_t;

typedef struct {
    char id[65];       /* of the open update, or empty */
    bool busy;         /* the motors must stay off: a new version comes, or runs on trial */
    bool ended;        /* the final answer is known. It stays until update_close */
    const char *error; /* of the final answer, or NULL */
    const char *text;
    char previous[32]; /* the version before the last good update, or empty */
} update_status_t;

/* ESP_ERR_INVALID_STATE before update_start_init. */
esp_err_t update_init(void);

/* Call it only if no update is open. */
void update_begin(const update_order_t *order);

/* No effect when the restart into the new version is near. */
void update_cancel(void);

/* Tell it again and again if all shafts stand. The update writes nothing before the first true. */
void update_motors_set(bool standing);

void update_read(update_status_t *out);

/* The final answer is sent. Writes the flash: call it only while the motors are off. */
void update_close(void);

#ifdef __cplusplus
}
#endif
