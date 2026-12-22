#include <string.h>
#include "bridge_frame.h"

#define RAW_MAX (1 + BRIDGE_FRAME_PAYLOAD + 2)

/* CRC-16/CCITT-FALSE */
static uint16_t crc(const uint8_t *data, size_t size)
{
    uint16_t crc = 0xFFFF;
    for (size_t i = 0; i < size; i++) {
        crc ^= (uint16_t)(data[i] << 8);
        for (int bit = 0; bit < 8; bit++) crc = (uint16_t)(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
    }
    return crc;
}

size_t bridge_frame_write(bridge_frame_channel_t channel, const void *payload, size_t size, uint8_t out[BRIDGE_FRAME_WIRE])
{
    if (size < 1 || size > BRIDGE_FRAME_PAYLOAD) return 0;
    uint8_t *raw = out + 1; /* COBS replaces each zero in place */
    raw[0] = channel;
    memcpy(raw + 1, payload, size);
    const uint16_t sum = crc(raw, 1 + size);
    raw[1 + size] = sum & 0xFF;
    raw[2 + size] = sum >> 8;
    const size_t end = size + 4;
    size_t code = 0;
    for (size_t i = 1; i < end; i++) {
        if (out[i]) continue;
        out[code] = i - code;
        code = i;
    }
    out[code] = end - code;
    out[end] = 0;
    return end + 1;
}

/* Decodes COBS in place and returns the new size, 0 if it is not valid. */
static size_t decode(uint8_t *data, size_t size)
{
    size_t from = 0, to = 0;
    while (from < size) {
        const uint8_t code = data[from++];
        if (code - 1u > size - from) return 0;
        memmove(data + to, data + from, code - 1);
        from += code - 1;
        to += code - 1;
        if (code < 0xFF && from < size) data[to++] = 0;
    }
    return to;
}

bridge_frame_result_t bridge_frame_read(bridge_frame_reader_t *reader, uint8_t byte, bridge_frame_t *out)
{
    uint8_t *data = reader->data;
    if (byte) {
        if (reader->size < sizeof reader->data) data[reader->size] = byte;
        if (reader->size <= sizeof reader->data) reader->size++; /* one more than fits: too long */
        return BRIDGE_FRAME_NONE;
    }
    size_t size = reader->size;
    reader->size = 0;
    if (size == 0) return BRIDGE_FRAME_NONE;
    if (size > sizeof reader->data) return BRIDGE_FRAME_DAMAGED;
    size = decode(data, size);
    if (size < 4 || size > RAW_MAX || crc(data, size - 2) != (data[size - 2] | data[size - 1] << 8)) return BRIDGE_FRAME_DAMAGED;
    if (data[0] != BRIDGE_FRAME_MODEM && data[0] != BRIDGE_FRAME_CONTROL) return BRIDGE_FRAME_DAMAGED;
    *out = (bridge_frame_t){data[0], data + 1, size - 3};
    return BRIDGE_FRAME_WHOLE;
}

bool bridge_frame_is_version(const uint8_t *text, size_t size)
{
    int commas = 0;
    if (size > BRIDGE_FRAME_VERSION) return false;
    for (size_t i = 0; i < size; i++) {
        if (text[i] < ' ' || text[i] > '~') return false;
        if (text[i] != ',') continue;
        if (i == 0 || text[i - 1] == ',') return false;
        commas++;
    }
    return commas == 2 && text[size - 1] != ',';
}
