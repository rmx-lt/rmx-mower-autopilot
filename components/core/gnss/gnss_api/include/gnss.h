#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* wiki Mower-Protocol, Keys: the same values in the same order */
typedef enum { GNSS_FIX_NONE, GNSS_FIX_SINGLE, GNSS_FIX_DGPS, GNSS_FIX_RTK_FLOAT, GNSS_FIX_RTK_FIXED } gnss_fix_t;

/* Of the antenna, all from one measurement. NAN: unknown. */
typedef struct {
    unsigned reading;       /* the number of the measurement. 0: none */
    bool answers;           /* false: no good message from the module, and nothing below is known */
    gnss_fix_t fix;
    unsigned satellites;    /* used for the position */
    double latitude;        /* degrees, float is too coarse for 2 cm */
    double longitude;
    float height;           /* m above the sea */
    float accuracy;         /* m, horizontal, one standard deviation */
    float correction_age;   /* s */
    float speed;            /* m/s over the ground */
    float direction;        /* degrees of the movement, clockwise from north. Unknown while the antenna stands still */
} gnss_position_t;

esp_err_t gnss_init(void);

void gnss_read(gnss_position_t *out);

#ifdef __cplusplus
}
#endif
