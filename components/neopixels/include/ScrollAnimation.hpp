#pragma once
#include <cstdint>
#include "FieldAnimations.hpp"

/* Amiga style text scroller (animation id 18), port of Scroll from python/animations2d.py.
   Parameters, little endian, every one is optional (missing ones get the default):
     H speed=500      500 = 7 columns of lamps per second
     B font=1         0 thin 5x7, 1 bold (upper case only, '*' = heart)
     B spacing=2      empty columns between letters
     H zoom=0         height of one font row in lamps * 100, 0 = as big as fits (depends on wave)
     H width=100      width of the letters in %, 100 = proportional to their height
     B wave=3         amplitude of the sine wave in lamps
     B wave_len=24    length of the wave in columns
     H wave_speed=100
     B color=0        0 hue per text row, 1 chrome, 2 hue along the text, 3 fire, 4 xmas
     H hue_min=0, H hue_max=360   range of hues (degrees) for color 0 and 2
     b hue_inc=20     hue step per font row (color 0) / per text column (color 2)
     h hue_speed=100  degrees per second
     B bg=1           0 black, 1 dim raster bars, 2 star field
     B smooth=1       0 = the text moves in steps of a whole column
     H fade_ms=60     time constant of the colour change of a single lamp, 0 = off
     B brightness=100
     B flip=0
     B text length, then the text (ASCII) */
namespace Neopixel
{
class ScrollAnimation : public FieldAnimation
{
public:
    static constexpr int MAX_TEXT = 220;
    static constexpr int NUM_STARS = 14;
    ScrollAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
    ~ScrollAnimation();

protected:
    void render(double t) override;
    void buildColumns(const char* text, int length, const uint8_t* font, uint8_t spacing);
    float coverage(int tc, float y0, float y1) const;
    float hueInRange(float deg) const;

    struct Star
    {
        uint8_t row;
        float speed, phase;
    };
    uint8_t* columns {nullptr};     // the whole text as font columns, bit 0 = top row
    int n_columns {0};
    uint8_t font_h {7};
    float* shown {nullptr};         // colours displayed now, 3 floats per lamp
    float* wave_offset {nullptr};   // per column
    Star stars[NUM_STARS];
    double pos {0};                 // position in the text [font columns], never wrapped

    float scroll_speed;             // lamp columns / s
    float zoom, hz;                 // lamps per font row, lamp columns per font column
    float wave, wave_len, wave_speed;
    float hue_min, hue_span, hue_inc, hue_speed;
    float fade_ms;
    uint8_t color, bg, smooth;
};
}
