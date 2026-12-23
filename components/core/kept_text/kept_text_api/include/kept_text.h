#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Entries in a ring of memory that a restart does not clear (RTC_NOINIT_ATTR). It has no lock. */
typedef struct {
    uint32_t check; /* of the rest of this head */
    uint32_t size, from, used; /* bytes */
    uint32_t first, next;      /* numbers of the entries */
    uint8_t data[];
} kept_text_t;

/* Finds the entries from before the restart. If the memory lost its content, it starts empty. memory: for uint32_t */
kept_text_t *kept_text_init(void *memory, size_t size);

/* The oldest ones go until it fits. An entry that never fits is lost. */
void kept_text_add(kept_text_t *kept, const void *data, uint16_t size);

/* The entries have the numbers first to next - 1. Returns the size of the entry, 0 if it is gone. A longer one than room is cut. */
size_t kept_text_read(const kept_text_t *kept, uint32_t number, void *out, size_t room);

/* This entry and all older ones. */
void kept_text_remove(kept_text_t *kept, uint32_t number);

#ifdef __cplusplus
}
#endif
