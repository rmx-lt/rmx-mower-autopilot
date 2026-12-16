#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Turns the question in message into its answer and returns the new size, 0 if it is no question. room is the size of the buffer. */
size_t name_answer_write(uint8_t *message, size_t size, size_t room, const char *own_name);

#ifdef __cplusplus
}
#endif
