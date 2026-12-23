#pragma once
/* Firmware sources get their console output caught here. */
#include <stddef.h>
#include <stdio.h>
#include <string.h>
int sim_printf(const char *format, ...) __attribute__((format(gnu_printf, 1, 2)));
size_t sim_strlcpy(char *to, const char *from, size_t size);
#define printf sim_printf
#define strlcpy sim_strlcpy
#include <stdarg.h>
int sim_vprintf(const char *format, va_list args);
#define vprintf sim_vprintf
