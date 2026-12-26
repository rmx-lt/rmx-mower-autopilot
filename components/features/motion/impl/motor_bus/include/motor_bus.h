#pragma once

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "motor_bus_chip.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Use every motor bus function from one task only. After a failed message, all others fail until motor_bus_repair_ioctl_renew, or a close
 * and an open. */
esp_err_t motor_bus_open(void);

/* For every chip but the hub */
esp_err_t motor_bus_read(motor_bus_chip_t chip, uint8_t reg, uint8_t *out, size_t size);

#ifdef __cplusplus
}
#endif
