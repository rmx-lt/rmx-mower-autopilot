#pragma once

#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How many devices are on the network. Negative: it is not open. */
int access_point_driver_ioctl_clients(void);

/* How the mower receives the device with this IPv4 address, in dBm. 0: not known. Without a device of this address, it is the first one.
 * It waits for the Wi-Fi chip, up to 5 s. Only one task calls it. */
int access_point_driver_ioctl_signal(uint32_t address);

esp_err_t access_point_driver_open(const char *name, const char *password);

#define ACCESS_POINT_INTERFACE_SIZE 6

/* The name of the network for the IP stack. A server that uses it is not open to the internet. */
esp_err_t access_point_driver_ioctl_interface(char out[ACCESS_POINT_INTERFACE_SIZE]);

#ifdef __cplusplus
}
#endif
