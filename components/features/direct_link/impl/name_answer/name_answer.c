#include <stdbool.h>
#include <string.h>
#include <strings.h>
#include "name_answer.h"

#define HEAD 12
#define TYPE_A 1
#define CLASS_IN 1
#define REFUSED 5

size_t name_answer_write(uint8_t *message, size_t size, size_t room, const char *own_name)
{
    /* Only a standard question, and one per message. */
    if (size < HEAD || (message[2] & 0xF8) || message[4] != 0 || message[5] != 1) return 0;
    char name[256];
    size_t at = HEAD, length = 0;
    while (at < size && message[at]) {
        const size_t label = message[at];
        if (label > 63 || at + label >= size || length + label + 1 >= sizeof name) return 0;
        memcpy(name + length, message + at + 1, label);
        length += label;
        name[length++] = '.';
        at += label + 1;
    }
    if (length == 0 || at + 5 > size) return 0;
    name[length - 1] = 0;
    const int type = message[at + 1] << 8 | message[at + 2], class = message[at + 3] << 8 | message[at + 4];
    at += 5;
    const bool own = own_name[0] && strlen(name) == length - 1 && strcasecmp(name, own_name) == 0;
    message[2] = 0x84 | (message[2] & 1); /* an answer from the owner of the name, with the client's wish for recursion */
    message[3] = own ? 0 : REFUSED;
    memset(message + 6, 0, 6); /* no records follow, also not the ones of the client */
    if (!own || type != TYPE_A || class != CLASS_IN) return at;
    static const uint8_t record[] = {0xC0, HEAD, 0, TYPE_A, 0, CLASS_IN, 0, 0, 0, 60, 0, 4, 192, 168, 4, 1};
    if (at + sizeof record > room) return 0;
    message[7] = 1;
    memcpy(message + at, record, sizeof record);
    return at + sizeof record;
}
