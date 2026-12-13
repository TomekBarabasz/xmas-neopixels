#pragma once
#include <cstdint>

namespace Neopixel
{
struct Strips;

/* 2D geometry of the wall built from vertical strips.
   Every lamp gets a position in *physical* units (1 = distance between two lamps
   inside a strip), centred in the middle of the wall. Shorter strips are stretched
   to the height of the longest one. Row 0 is the lamp with the lowest index on a
   strip with dir=1 (same convention as python/animations2d.py), flip turns it over. */
struct Grid2D
{
    struct Point
    {
        uint16_t idx;   // led index
        uint8_t  col;   // strip number
        float    row;   // 0 .. rows-1
        float    x,y;   // centred physical position
    };
    // physical distance between strips / distance between lamps in a strip
    static constexpr float ASPECT = 5.0f / 3.0f;

    Grid2D(const Strips* strips, bool flip = false, float aspect = ASPECT);
    ~Grid2D();
    Grid2D(const Grid2D&) = delete;
    Grid2D& operator=(const Grid2D&) = delete;

    Point*   points {nullptr};
    uint16_t count {0};     // number of lamps
    uint16_t cols {0};      // number of strips
    uint16_t rows {0};      // lamps in the longest strip
    float    hw {0}, hh {0};// half width / half height in physical units
};
}
