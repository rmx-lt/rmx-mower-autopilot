#pragma once
/* The two places of the firmware and the bootloader with its way back. A restart ends the program with SIM_RESTART
 * and leaves the flash in a file for the next one. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define SIM_RESTART 77
#define SIM_IMAGE_MAX 0x20000

extern const char *sim_restart_file; /* NULL: a restart is an error */

/* Writes what sim_firmware_start reads. */
void sim_firmware_save(const char *path);

/* Before sim_boot: the bootloader starts what is in the file, or the image. */
void sim_firmware_start(void);
void sim_firmware_start_with(const uint8_t *image, size_t size);

/* The version that the next restart starts */
const char *sim_firmware_next(void);

/* For sim.c */
void sim_saving(void);
void sim_nvs_write(FILE *to);
bool sim_nvs_read(FILE *from);
