#include <stdatomic.h>
#include <stdbool.h>
#include "kept_text.h"

#define HEAD sizeof(uint16_t) /* the size of each entry, before its bytes */

static uint32_t checksum(const kept_text_t *k)
{
    const uint32_t words[] = {k->size, k->from, k->used, k->first, k->next};
    uint32_t sum = 0x4B455054; /* change it with the layout */
    for (unsigned i = 0; i < sizeof words / sizeof *words; i++) sum = (sum ^ words[i]) * 16777619;
    return sum;
}

/* A crash can come at any moment: the bytes are there before the head counts them. */
static void seal(kept_text_t *k)
{
    atomic_signal_fence(memory_order_seq_cst);
    k->check = checksum(k);
    atomic_signal_fence(memory_order_seq_cst);
}

static uint8_t *at(const kept_text_t *k, uint32_t offset) { return (uint8_t *)&k->data[(k->from + offset) % k->size]; }

static uint32_t entry_size(const kept_text_t *k, uint32_t offset) { return *at(k, offset) | *at(k, offset + 1) << 8; }

static bool is_whole(const kept_text_t *k, size_t size)
{
    if (k->check != checksum(k) || k->size != size || k->from >= size || k->used > size) return false;
    uint32_t offset = 0;
    for (uint32_t n = k->first; n != k->next; n++) {
        if (offset + HEAD > k->used) return false;
        offset += HEAD + entry_size(k, offset);
    }
    return offset == k->used;
}

kept_text_t *kept_text_init(void *memory, size_t size)
{
    kept_text_t *k = memory;
    size -= sizeof *k;
    if (is_whole(k, size)) return k;
    k->size = size;
    k->from = k->used = k->first = k->next = 0;
    seal(k);
    return k;
}

static void drop_first(kept_text_t *k)
{
    const uint32_t size = HEAD + entry_size(k, 0);
    k->from = (k->from + size) % k->size;
    k->used -= size;
    k->first++;
    seal(k);
}

void kept_text_add(kept_text_t *k, const void *data, uint16_t size)
{
    const uint32_t needed = HEAD + size;
    if (needed > k->size) return;
    while (k->used + needed > k->size) drop_first(k);
    *at(k, k->used) = size & 0xFF;
    *at(k, k->used + 1) = size >> 8;
    for (uint32_t i = 0; i < size; i++) *at(k, k->used + HEAD + i) = ((const uint8_t *)data)[i];
    atomic_signal_fence(memory_order_seq_cst);
    k->used += needed;
    k->next++;
    seal(k);
}

size_t kept_text_read(const kept_text_t *k, uint32_t number, void *out, size_t room)
{
    if (number - k->first >= k->next - k->first) return 0;
    uint32_t offset = 0;
    for (uint32_t n = k->first; n != number; n++) offset += HEAD + entry_size(k, offset);
    const uint32_t size = entry_size(k, offset);
    for (uint32_t i = 0; i < size && i < room; i++) ((uint8_t *)out)[i] = *at(k, offset + HEAD + i);
    return size;
}

void kept_text_remove(kept_text_t *k, uint32_t number)
{
    if (number - k->first >= k->next - k->first) return;
    while (k->first != number + 1) drop_first(k);
}
