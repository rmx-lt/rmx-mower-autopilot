#pragma once

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Metres. The origin is the middle of the drive axle. x points forward, y points left. */
typedef struct { float x, y; } geometry_point_t;

#define GEOMETRY_OUTLINE 10

typedef struct {
    geometry_point_t outline[GEOMETRY_OUTLINE]; /* of the body from above */
    float track_width;                          /* between the middles of the wheels */
    float wheel_diameter, wheel_width;
    geometry_point_t antenna;                   /* the middle of the GNSS antenna. The firmware counts on y = 0 */
    geometry_point_t blade;
    float blade_diameter, cut_width;
} geometry_t;

/* It always works: the sizes are constants. */
esp_err_t geometry_init(void);

const geometry_t *geometry_get(void);

#ifdef __cplusplus
}
#endif
