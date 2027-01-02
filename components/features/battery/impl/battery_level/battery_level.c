#include "battery_level.h"

#define REST_S 60.0f /* a lead-acid battery recovers slowly after a load */
#define START_S 2.0f /* the first level comes early, so that an old or missing one never shows for long */
#define SMOOTH_S 10.0f
#define AVERAGE_S 1.0f
#define POINTS 5
#define NO_BATTERY 8.0f /* volts: the board runs from USB and the battery is not connected */

/* Voltage at rest of a 12 V lead-acid battery. The charger of the mower ends at 13.0 V. */
static const struct { float volts, level; } s_curve[POINTS] = {{11.8f, 0}, {12.0f, 25}, {12.2f, 50}, {12.4f, 75}, {13.0f, 100}};

static float level_at(float volts)
{
    if (volts <= s_curve[0].volts) return 0;
    for (int i = 1; i < POINTS; i++) {
        if (volts > s_curve[i].volts) continue;
        const float part = (volts - s_curve[i - 1].volts) / (s_curve[i].volts - s_curve[i - 1].volts);
        return s_curve[i - 1].level + part * (s_curve[i].level - s_curve[i - 1].level);
    }
    return 100;
}

void battery_level_update(battery_level_t *battery, float volts, bool motors_on, float dt)
{
    battery->average = battery->average == 0 ? volts : battery->average + (volts - battery->average) * dt / (dt + AVERAGE_S);
    if (volts < NO_BATTERY) battery->known = false;
    battery->rest_s = motors_on || volts < NO_BATTERY ? 0 : battery->rest_s + dt;
    if (battery->rest_s < (battery->known ? REST_S : START_S)) {
        battery->volts = volts;
        return;
    }
    battery->volts += (volts - battery->volts) * dt / (dt + SMOOTH_S);
    battery->level = level_at(battery->volts);
    battery->known = true;
}
