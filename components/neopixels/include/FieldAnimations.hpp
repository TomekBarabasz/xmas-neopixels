#pragma once
#include <cstdint>
#include "animation.hpp"
#include "color.hpp"

/* Full-screen "field" animations, ports of python/animations2d.py :
     15 Plasma, 16 Lava, 17 Aurora
   Parameters (little endian, every one is optional - missing ones get the default):
     Plasma : H speed=500, H scale=100, B palette=0, H color_speed=100, B brightness=100, B flip=0
     Lava   : H speed=500, B n_blobs=6, H size=100, B palette=0, B brightness=100, B flip=0
     Aurora : H speed=500, B brightness=100, B flip=0
   speed 500 = normal, other percent-like parameters 100 = 1.0 */
namespace Neopixel
{
struct LedStrip;
struct Strips;
struct RandomGenerator;
struct Grid2D;

struct ColorStop
{
    uint8_t pos;    // 0..255
    RGB color;
};

class FieldAnimation : public Animation
{
public:
    static constexpr uint16_t FRAME_DELAY_MS = 10;   // on top of the time needed to send a frame
    ~FieldAnimation();
    void step() override;
    uint16_t get_delay_ms() override { return FRAME_DELAY_MS; }

protected:
    FieldAnimation(LedStrip *strip);
    void init(const Strips*, uint16_t speed, uint8_t brightness, bool flip);
    void makeLut(const ColorStop* stops, int count);
    // called once per frame, t = animation time in seconds (already scaled by speed)
    virtual void render(double t) = 0;
    void put(uint16_t idx, float r, float g, float b);
    void put(uint16_t idx, const RGB& c) { put(idx, c.r, c.g, c.b); }

    LedStrip* strip {nullptr};
    Grid2D* grid {nullptr};
    RGB* lut {nullptr};         // 256 colours
    double time {0};            // animation time [s], scaled by speed
    float dt {0};               // real time since the previous frame [s]
    uint32_t last_ms {0};
    uint16_t speed {500};
    float gain {1.0f};          // brightness
    bool started {false};
};

class PlasmaAnimation : public FieldAnimation
{
public:
    static constexpr int NUM_PALETTES = 5;
    PlasmaAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
protected:
    void render(double t) override;
    float scale;
    float color_speed;
};

class LavaAnimation : public FieldAnimation
{
public:
    static constexpr int MAX_BLOBS = 12;
    static constexpr int NUM_PALETTES = 4;
    LavaAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
protected:
    void render(double t) override;
    struct Blob
    {
        float x0;       // home column position
        float wx,px;    // horizontal wobble : angular speed, phase
        float wy,py;    // vertical travel : angular speed, phase
        float R;        // radius of the surface
    };
    Blob blobs[MAX_BLOBS];
    uint8_t n_blobs;
    float merge;        // reach of the bridges between blobs, lamp rows
};

// A few small balls, each in its own colour, wandering over a black wall; balls that come
// close flow into one shape and part again.
class BlobsAnimation : public FieldAnimation
{
public:
    static constexpr int MAX_BALLS = 8;
    BlobsAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
protected:
    void render(double t) override;
    void move(float dt);
    struct Ball
    {
        float x,y;
        float vx,vy;
        float v;        // speed, lamp rows / s
        float r;
        float hue;      // 0..1
    };
    Ball balls[MAX_BALLS];
    uint8_t n_balls;
    float merge;        // reach of the bridges between balls, lamp rows
    float attract;
    float hue_speed;    // turns / s
};

// Game of life that never ends : cells also survive with 4 neighbours and die of old age,
// they change colour and get darker as they age. See python/animations2d.py (Life).
class LifeAnimation : public FieldAnimation
{
public:
    static constexpr int NUM_RULES = 3;
    LifeAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
    ~LifeAnimation();
protected:
    void render(double t) override;
    void sow(float p, bool any_age);
    void nextGeneration();
    int lifespan();
    int alive() const;
    uint8_t& cell(uint8_t* a, int x, int y) const { return a[x * H + y]; }

    RandomGenerator* rand;
    int W {0}, H {0};
    uint8_t* age {nullptr};     // 0 = dead, else generations lived + 1
    uint8_t* next {nullptr};
    uint8_t* life {nullptr};    // age at which the cell dies
    uint16_t* lamp_cell {nullptr};  // cell shown by every lamp
    float* cur {nullptr};       // current colour of every lamp, r,g,b
    uint16_t born_mask, survive_mask;   // bit n : n neighbours
    uint8_t max_age;
    uint8_t min_density, max_density;   // %
    float hue_min, hue_max;     // turns
    float fade_ms;
    bool wrap;
    bool first {true};
    float wait {0};             // time to the next generation, s
};

class AuroraAnimation : public FieldAnimation
{
public:
    AuroraAnimation(LedStrip *strip, int datasize, void *data, const Strips*, RandomGenerator*);
    ~AuroraAnimation();
protected:
    void render(double t) override;
    struct Curtain
    {
        float edge;     // row of the lower edge
        float inten;
        float length;   // length of the tail in rows
    };
    Curtain* curtains {nullptr};    // 2 layers for every column
};
}
