#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GNSS_MESSAGE_LINE 512 /* a BESTNAVA has about 300 */

typedef enum { GNSS_MESSAGE_NONE, GNSS_MESSAGE_SINGLE, GNSS_MESSAGE_CODE_CORRECTED, GNSS_MESSAGE_FLOAT, GNSS_MESSAGE_FIXED } gnss_message_kind_t;

typedef struct {
    gnss_message_kind_t kind; /* NONE: only the satellites are valid */
    unsigned satellites;
    double latitude, longitude;
    double height;
    double latitude_deviation, longitude_deviation; /* m */
    double correction_age;                          /* s */
    bool moves_known;                               /* the next three are valid */
    double speed, track;
    double speed_deviation;                         /* m/s, INFINITY: the module did not send it */
} gnss_message_t;

/* All zero at the start */
typedef struct {
    char line[GNSS_MESSAGE_LINE];
    size_t size; /* 0: waits for the start of a message */
} gnss_message_reader_t;

/* True: this byte ended a whole and undamaged position message. */
bool gnss_message_read(gnss_message_reader_t *reader, char byte, gnss_message_t *out);

typedef enum {
    GNSS_MESSAGE_NOTHING,
    GNSS_MESSAGE_GGA,   /* with a position */
    GNSS_MESSAGE_START, /* the module started and forgot its commands */
} gnss_message_sentence_t;

/* What this byte ended: a whole and undamaged sentence, which is in the line of the reader, without its $ and its end. It needs its own
 * reader. */
gnss_message_sentence_t gnss_message_read_sentence(gnss_message_reader_t *reader, char byte);

#ifdef __cplusplus
}
#endif
