#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* How many devices are on the network. Negative: it is not open. */
int access_point_driver_ioctl_clients(void);

esp_err_t access_point_driver_open(const char *name, const char *password);

#define ACCESS_POINT_INTERFACE_SIZE 6

/* The name of the network for the IP stack. A server that uses it is not open to the internet. */
esp_err_t access_point_driver_ioctl_interface(char out[ACCESS_POINT_INTERFACE_SIZE]);

#ifdef __cplusplus
}
#endif
