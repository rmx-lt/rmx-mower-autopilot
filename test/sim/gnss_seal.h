#pragma once
#include <stdint.h>
#include <stdio.h>
/* Writes #<text>*<checksum> CR LF, as the GNSS module does. */
static inline int gnss_seal(char *out, size_t size, const char *text)
{
    uint32_t crc = 0;
    for (const char *c = text; *c; c++) {
        crc ^= (uint8_t)*c;
        for (int bit = 0; bit < 8; bit++) crc = crc & 1 ? crc >> 1 ^ 0xEDB88320 : crc >> 1;
    }
    return snprintf(out, size, "#%s*%08x\r\n", text, (unsigned)crc);
}
