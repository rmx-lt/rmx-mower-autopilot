#include "geometry.h"

/* wiki Mower-Hardware, section Geometry, has the source of each value. */
static const geometry_t s_geometry = {
    .outline = {{-0.15f, 0.1375f}, {-0.15f, -0.1375f}, {0.205f, -0.1375f}, {0.2675f, -0.2f}, {0.3675f, -0.2f},
                {0.43f, -0.1375f}, {0.43f, 0.1375f}, {0.3675f, 0.2f}, {0.2675f, 0.2f}, {0.205f, 0.1375f}},
    .track_width = 0.375f,
    .wheel_diameter = 0.30f,
    .wheel_width = 0.05f,
    .antenna = {0.18f, 0},
    .blade = {0.18f, 0},
    .blade_diameter = 0.22f,
    .cut_width = 0.22f,
};

esp_err_t geometry_init(void) { return ESP_OK; }

const geometry_t *geometry_get(void) { return &s_geometry; }
