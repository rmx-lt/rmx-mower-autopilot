#include "axle_position.h"
#include <math.h>
#include <stdlib.h>

#define DEGREES 57.2957795f /* in a rad */
#define METRES 111195.0 /* in a degree of latitude, good to 0.5 %: 1 mm for the antenna */
/* The direction comes up to 0.2 s later than the wheels. So a new way to drive must last a moment, and the heading follows slowly. */
#define STEADY 4
#define PART 0.1f /* of the difference, for each direction. With 10 per second it follows in about 1 s */

static float turned(float degrees) { return degrees - 360 * floorf(degrees / 360); }

void axle_position_roll(axle_position_t *axle, const axle_position_size_t *size, float left, float right, float seconds)
{
    const float turn = (right - left) / size->track_width * seconds;
    axle->forward += (left + right) / 2 * seconds;
    axle->turn += turn;
    axle->heading = turned(axle->heading - turn * DEGREES);
}

void axle_position_look(axle_position_t *axle, const axle_position_size_t *size, float direction)
{
    const float forward = axle->forward, side = axle->turn * size->ahead;
    axle->forward = axle->turn = 0;
    /* In a turn on the spot the antenna moves to the side, and a small error of the time gives a large one of the heading. */
    if (!isfinite(direction) || fabsf(forward) <= 2 * fabsf(side)) {
        axle->steady = 0;
        return;
    }
    if (forward > 0) axle->steady = axle->steady > 0 ? axle->steady + 1 : 1;
    else axle->steady = axle->steady < 0 ? axle->steady - 1 : -1;
    if (abs(axle->steady) < STEADY) return;
    axle->steady = forward > 0 ? STEADY : -STEADY;
    const float measured = direction + atan2f(side, forward) * DEGREES;
    const float difference = remainderf(measured - axle->heading, 360);
    axle->heading = turned(isfinite(axle->heading) ? axle->heading + PART * difference : measured);
}

void axle_position_move(const axle_position_t *axle, const axle_position_size_t *size, double *latitude, double *longitude)
{
    if (!isfinite(axle->heading)) return;
    const float heading = axle->heading / DEGREES;
    const double east = METRES * cosf((float)*latitude / DEGREES);
    *latitude -= size->ahead * cosf(heading) / METRES;
    *longitude -= size->ahead * sinf(heading) / east;
}
