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

/* The GGA sentence without its $ and its end, if this byte ended a whole and undamaged one with a position. NULL otherwise. The text stays
 * until the next byte. It needs its own reader. */
const char *gnss_message_read_gga(gnss_message_reader_t *reader, char byte);

#ifdef __cplusplus
}
#endif
