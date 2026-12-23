#pragma once
#include <stddef.h>
#include <stdint.h>
/* CRC-24Q, one table entry at a time */
static inline uint32_t rtcm_checksum(const uint8_t *data, size_t size)
{
    uint32_t crc = 0;
    while (size--) {
        uint32_t entry = (crc >> 16 ^ *data++) << 16;
        for (int bit = 0; bit < 8; bit++) entry = entry & 0x800000 ? entry << 1 ^ 0x1864CFB : entry << 1;
        crc = (crc << 8 ^ entry) & 0xFFFFFF;
    }
    return crc;
}
/* Of a list of messages, in their order */
static inline uint32_t rtcm_sum(uint32_t sum, const uint8_t *data, size_t size)
{
    while (size--) sum = (sum ^ *data++) * 16777619u;
    return sum;
}
