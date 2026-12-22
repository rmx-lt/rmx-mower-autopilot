#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BRIDGE_FRAME_PAYLOAD 251
#define BRIDGE_FRAME_WIRE 256
#define BRIDGE_FRAME_VERSION 96

typedef enum { BRIDGE_FRAME_MODEM = 1, BRIDGE_FRAME_CONTROL = 2 } bridge_frame_channel_t;

typedef enum { BRIDGE_FRAME_NONE, BRIDGE_FRAME_WHOLE, BRIDGE_FRAME_DAMAGED } bridge_frame_result_t;

/* All zero at the start. */
typedef struct {
    uint8_t data[BRIDGE_FRAME_WIRE];
    size_t size;
} bridge_frame_reader_t;

/* The payload points into the reader, until the next byte. */
typedef struct {
    bridge_frame_channel_t channel;
    const uint8_t *payload;
    size_t size;
} bridge_frame_t;

/* size: 1 to BRIDGE_FRAME_PAYLOAD. Returns the size on the wire. */
size_t bridge_frame_write(bridge_frame_channel_t channel, const void *payload, size_t size, uint8_t out[BRIDGE_FRAME_WIRE]);

bridge_frame_result_t bridge_frame_read(bridge_frame_reader_t *reader, uint8_t byte, bridge_frame_t *out);

/* <name>,<version>,<commit> */
bool bridge_frame_is_version(const uint8_t *text, size_t size);

#ifdef __cplusplus
}
#endif
