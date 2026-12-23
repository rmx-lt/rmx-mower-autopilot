#pragma once

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float track_width; /* m */
    float ahead;       /* m, from the axle to the antenna */
} axle_position_size_t;

/* Start it with the heading NAN and the rest 0. */
typedef struct {
    float heading;       /* degrees, clockwise from north. NAN: unknown */
    float forward, turn; /* m and rad to the left, by the wheels since the last direction */
    int steady;          /* directions since the wheels began to drive this way. Negative: backward */
} axle_position_t;

/* Follows the wheels, at each step. left and right in m/s. */
void axle_position_roll(axle_position_t *axle, const axle_position_size_t *size, float left, float right, float seconds);

/* Takes the direction in which the antenna moves, once for each measurement. NAN: it stands. */
void axle_position_look(axle_position_t *axle, const axle_position_size_t *size, float direction);

/* Moves the place of the antenna to the middle of the axle. Without a heading it changes nothing. */
void axle_position_move(const axle_position_t *axle, const axle_position_size_t *size, double *latitude, double *longitude);

#ifdef __cplusplus
}
#endif
