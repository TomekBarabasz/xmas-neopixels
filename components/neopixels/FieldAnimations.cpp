#include <cstdint>
#include <cmath>
#include <color.hpp>
#include <led_strip.hpp>
#include <collections.hpp>
#include <utils.hpp>
#include <math_utils.hpp>
#include <random.hpp>
#ifndef UNIT_TEST
 #include <freertos/FreeRTOS.h>
 #include <freertos/task.h>
 #include <esp_log.h>
#else
 #define ESP_LOGI(tag,format,...)
#endif
#include <Grid2D.hpp>
#include <FieldAnimations.hpp>

namespace Neopixel
{
namespace
{
constexpr float TWO_PI = 6.2831853f;

#ifndef UNIT_TEST
inline uint32_t millis() { return xTaskGetTickCount() * portTICK_PERIOD_MS; }
#else
// unit tests : every frame takes exactly 40 ms
inline uint32_t millis() { static uint32_t ms = 0; ms += 40; return ms; }
#endif

// sin() built on the integer approximation from math_utils - much cheaper than sinf
inline float fsin(float x)
{
    return sin_16b(uint16_t(int32_t(x * (65536.0f / TWO_PI)))) * (1.0f / 32767.0f);
}
inline float fcos(float x) { return fsin(x + TWO_PI / 4); }

// t * w reduced to 0..2pi. Done in double, a few times per frame, so the animation
// stays smooth after many hours (a float would run out of resolution)
inline float phase(double t, double w)
{
    return float(fmod(t * w, double(TWO_PI)));
}
inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// exp(-x) for x >= 0, error < 1.5%
inline float exp_neg(float x)
{
    return 1.0f / (1.0f + x * (1.0f + x * (0.48f + x * 0.235f)));
}
inline float random01(RandomGenerator* rand)
{
    return (rand->make_random() & 0xFFFF) * (1.0f / 65535.0f);
}
inline float randomRange(RandomGenerator* rand, float a, float b)
{
    return a + (b - a) * random01(rand);
}
}

// ------------------------------------------------------------------------------------
FieldAnimation::FieldAnimation(LedStrip *strip) : strip(strip)
{
    lut = new RGB[256];
}
FieldAnimation::~FieldAnimation()
{
    delete grid;
    delete[] lut;
}
void FieldAnimation::init(const Strips* lines, uint16_t speed_, uint8_t brightness, bool flip)
{
    grid = new Grid2D(lines, flip);
    speed = speed_;
    gain = brightness / 100.0f;
}
void FieldAnimation::makeLut(const ColorStop* stops, int count)
{
    int s = 0;
    for (int i=0; i<256; ++i)
    {
        while (s < count - 2 && i > stops[s+1].pos) ++s;
        const auto & a = stops[s];
        const auto & b = stops[s+1];
        const int span = b.pos - a.pos;
        const int f = span > 0 ? clamp((i - a.pos) * 256 / span, 0, 256) : 0;
        lut[i] = { uint8_t(a.color.r + (((b.color.r - a.color.r) * f) >> 8)),
                   uint8_t(a.color.g + (((b.color.g - a.color.g) * f) >> 8)),
                   uint8_t(a.color.b + (((b.color.b - a.color.b) * f) >> 8)) };
    }
}
void FieldAnimation::put(uint16_t idx, float r, float g, float b)
{
    const RGB c = { uint8_t(clamp(int(r * gain), 0, 255)),
                    uint8_t(clamp(int(g * gain), 0, 255)),
                    uint8_t(clamp(int(b * gain), 0, 255)) };
    strip->fillPixelsRGB(idx, 1, c);
}
void FieldAnimation::step()
{
    const uint32_t now = millis();
    // limit dt so a hiccup does not make the animation jump
    const uint32_t dt_ms = started ? min(now - last_ms, uint32_t(200)) : 0;
    last_ms = now;
    started = true;
    dt = dt_ms * 0.001f;
    time += dt_ms * 0.001 * speed / 500.0;

    // lamps not belonging to any strip must be cleared too
    strip->fillPixelsRGB(0, strip->getLength(), {0,0,0});
    render(time);
    // Sending a frame to 450 WS2811 lamps takes ~27 ms. The frame must be completely sent before
    // the buffer is modified again (the driver reads it while sending) and the line needs a pause
    // before the next frame, otherwise the lamps latch garbage and flash.
    strip->refresh(true);
}

// ------------------------------------------------------------------------------------
// plasma
// ------------------------------------------------------------------------------------
namespace
{
const ColorStop PLASMA_RAINBOW[] = { {0,{255,0,0}}, {43,{255,255,0}}, {85,{0,255,0}}, {128,{0,255,255}}, {170,{0,0,255}}, {213,{255,0,255}}, {255,{255,0,0}} };
const ColorStop PLASMA_LAVA[]    = { {0,{10,0,0}}, {64,{160,0,0}}, {128,{255,90,0}}, {178,{255,210,40}}, {217,{200,20,0}}, {255,{10,0,0}} };
const ColorStop PLASMA_OCEAN[]   = { {0,{0,0,40}}, {77,{0,40,160}}, {140,{0,180,200}}, {178,{180,255,255}}, {217,{0,60,180}}, {255,{0,0,40}} };
const ColorStop PLASMA_XMAS[]    = { {0,{200,0,0}}, {51,{255,30,10}}, {84,{255,230,200}}, {128,{0,170,20}}, {178,{0,60,0}}, {217,{255,190,60}}, {255,{200,0,0}} };
const ColorStop PLASMA_PURPLE[]  = { {0,{40,0,90}}, {77,{200,0,160}}, {128,{255,120,60}}, {178,{0,160,220}}, {255,{40,0,90}} };
}
PlasmaAnimation::PlasmaAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator*) :
    FieldAnimation(strip)
{
    const auto speed_      = decode_safe<uint16_t>(data, datasize, 500);
    const auto scale_      = decode_safe<uint16_t>(data, datasize, 100);
    const auto palette     = decode_safe<uint8_t> (data, datasize, 0);
    const auto color_speed_= decode_safe<uint16_t>(data, datasize, 100);
    const auto brightness  = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip        = decode_safe<uint8_t> (data, datasize, 0);
    init(lines, speed_, brightness, flip != 0);
    scale = 0.15f * scale_ / 100.0f;
    color_speed = color_speed_ / 100.0f;
    switch (palette % NUM_PALETTES)
    {
        default:
        case 0: makeLut(PLASMA_RAINBOW, 7); break;
        case 1: makeLut(PLASMA_LAVA,    6); break;
        case 2: makeLut(PLASMA_OCEAN,   6); break;
        case 3: makeLut(PLASMA_XMAS,    7); break;
        case 4: makeLut(PLASMA_PURPLE,  5); break;
    }
    ESP_LOGI("Plasma", "Plasma animation : speed %d scale %d palette %d color_speed %d brightness %d flip %d",
             speed_, scale_, palette, color_speed_, brightness, flip);
}
void PlasmaAnimation::render(double t)
{
    const float k = scale;
    const float ph1 = phase(t, 0.9), ph2 = phase(t, 0.6), ph3 = phase(t, 1.1), ph4 = phase(t, 0.4);
    // a point wandering around, source of the circular wave
    const float cx = fsin(phase(t, 0.31)) * grid->hw;
    const float cy = fcos(phase(t, 0.23)) * grid->hh;
    const float rot = phase(t, 0.11);
    const float ca = fcos(rot), sa = fsin(rot);
    const float shift = float(fmod(t * 0.07 * color_speed, 1.0));

    const Grid2D::Point* p = grid->points;
    for (int i=0; i<grid->count; ++i, ++p)
    {
        const float X = p->x, Y = p->y;
        const float dx = X - cx, dy = Y - cy;
        float v = fsin(X * k + ph1);
        v += fsin((X * ca + Y * sa) * k * 1.3f - ph2);
        v += fsin(sqrtf(dx * dx + dy * dy) * k * 1.5f - ph3);
        v += fsin(Y * k * 0.8f + fsin(X * k * 0.7f + ph4) * 1.5f);
        // v in -4..4 -> ~0.9 turn of the palette
        put(p->idx, lut[int((v * 0.11f + shift) * 256.0f) & 255]);
    }
}

// ------------------------------------------------------------------------------------
// lava lamp
// ------------------------------------------------------------------------------------
namespace
{
// background until ~0.42, then rim, body, core
const ColorStop LAVA_CLASSIC[] = { {0,{25,0,30}}, {107,{25,0,30}}, {133,{200,10,0}}, {173,{255,90,0}},  {255,{255,200,40}} };
const ColorStop LAVA_BLUE[]    = { {0,{0,8,40}},  {107,{0,8,40}},  {133,{0,90,200}}, {173,{0,220,180}}, {255,{200,255,220}} };
const ColorStop LAVA_PINK[]    = { {0,{30,0,0}},  {107,{30,0,0}},  {133,{170,0,110}},{173,{255,40,160}},{255,{255,190,230}} };
// field value at the surface of a blob (where the palette leaves the background)
constexpr float LAVA_EDGE = 0.84f;
const ColorStop LAVA_XMAS[]    = { {0,{0,25,0}},  {107,{0,25,0}},  {133,{160,0,0}},  {173,{255,20,10}}, {255,{255,220,200}} };
}
LavaAnimation::LavaAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator* rand) :
    FieldAnimation(strip)
{
    const auto speed_     = decode_safe<uint16_t>(data, datasize, 500);
    const auto n_blobs_   = decode_safe<uint8_t> (data, datasize, 6);
    const auto size       = decode_safe<uint16_t>(data, datasize, 100);
    const auto palette    = decode_safe<uint8_t> (data, datasize, 0);
    const auto brightness = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip       = decode_safe<uint8_t> (data, datasize, 0);
    // added later, so it goes last : commands without it stay valid
    const auto merge_     = decode_safe<uint16_t>(data, datasize, 400);
    init(lines, speed_, brightness, flip != 0);
    merge = max(0.2f, merge_ / 100.0f);
    n_blobs = clamp<uint8_t>(n_blobs_, 1, MAX_BLOBS);
    for (int i=0; i<n_blobs; ++i)
    {
        auto & b = blobs[i];
        b.x0 = randomRange(rand, -0.75f, 0.75f) * grid->hw;
        b.wx = randomRange(rand, 0.05f, 0.12f);
        b.px = randomRange(rand, 0.0f, TWO_PI);
        b.wy = randomRange(rand, 0.10f, 0.25f);
        b.py = randomRange(rand, 0.0f, TWO_PI);
        const float r = randomRange(rand, 3.0f, 5.2f) * size / 100.0f;
        // where the field of a single metaball r^2 / (d^2 + 1) equals LAVA_EDGE
        b.R = sqrtf(max(0.0f, r * r / LAVA_EDGE - 1.0f));
    }
    switch (palette % NUM_PALETTES)
    {
        default:
        case 0: makeLut(LAVA_CLASSIC, 5); break;
        case 1: makeLut(LAVA_BLUE,    5); break;
        case 2: makeLut(LAVA_PINK,    5); break;
        case 3: makeLut(LAVA_XMAS,    5); break;
    }
    ESP_LOGI("Lava", "Lava animation : speed %d n_blobs %d size %d palette %d brightness %d flip %d merge %d",
             speed_, n_blobs, size, palette, brightness, flip, merge_);
}
void LavaAnimation::render(double t)
{
    float bx[MAX_BLOBS], by[MAX_BLOBS];
    const float hh = grid->hh;
    for (int i=0; i<n_blobs; ++i)
    {
        const auto & b = blobs[i];
        const float s = fsin(phase(t, b.wy) + b.py);
        // blobs linger at the top / bottom (cooling down / heating up)
        by[i] = hh * 1.05f * (1.5f * s - 0.5f * s * s * s);
        bx[i] = b.x0 + fsin(phase(t, b.wx) + b.px) * grid->hw * 0.25f;
    }
    const float wob_ph = phase(t, 0.5);
    const float k = merge;

    const Grid2D::Point* p = grid->points;
    for (int i=0; i<grid->count; ++i, ++p)
    {
        const float X = p->x, Y = p->y;
        // Blobs are joined with a smooth minimum of the distances to their surfaces : surfaces
        // closer than ~merge grow a bridge, a far blob has no influence.
        float sw = 0.0f, swr = 0.0f;
        for (int j=0; j<n_blobs; ++j)
        {
            const float dx = X - bx[j], dy = Y - by[j];
            const float w = expf(min(-(sqrtf(dx * dx + dy * dy) - blobs[j].R) / k, 60.0f));
            sw += w;
            swr += w * blobs[j].R;
        }
        float f = 0.0f;
        if (sw > 1e-30f)
        {
            const float R = swr / sw;                       // radius of the blob(s) that matter here
            const float d = max(0.0f, R - k * logf(sw));    // distance to the centre of the merged shape
            // same profile as a single metaball : LAVA_EDGE at the surface, brighter inside
            f = LAVA_EDGE * (R * R + 1.0f) / (d * d + 1.0f);
        }
        // pools of lava at the bottom and (smaller) at the top
        const float wob = fsin(X * 0.35f + wob_ph);
        f += max(0.0f, (Y - hh + 3.0f + wob) * 0.45f);
        f += max(0.0f, (-Y - hh + 1.5f - wob) * 0.45f);
        put(p->idx, lut[min(255, int(f * 128.0f))]);
    }
}

// ------------------------------------------------------------------------------------
// colour blobs
// ------------------------------------------------------------------------------------
namespace
{
constexpr float BLOBS_EDGE = 1.6f;      // width of the soft edge of a ball, lamp rows

// h 0..1 -> fully saturated colour, 0..255
inline void hue_to_rgb(float h, float& r, float& g, float& b)
{
    h = (h - floorf(h)) * 6.0f;
    const int i = int(h) % 6;
    const float f = h - int(h);
    const float v = 255.0f, q = 255.0f * (1.0f - f), t = 255.0f * f;
    switch (i)
    {
        case 0: r = v; g = t; b = 0; break;
        case 1: r = q; g = v; b = 0; break;
        case 2: r = 0; g = v; b = t; break;
        case 3: r = 0; g = q; b = v; break;
        case 4: r = t; g = 0; b = v; break;
        default:r = v; g = 0; b = q; break;
    }
}
}
BlobsAnimation::BlobsAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator* rand) :
    FieldAnimation(strip)
{
    const auto speed_     = decode_safe<uint16_t>(data, datasize, 500);
    const auto n_balls_   = decode_safe<uint8_t> (data, datasize, 4);
    const auto radius     = decode_safe<uint16_t>(data, datasize, 300);
    const auto merge_     = decode_safe<uint16_t>(data, datasize, 200);
    const auto hue_min    = decode_safe<uint16_t>(data, datasize, 0);
    const auto hue_max    = decode_safe<uint16_t>(data, datasize, 360);
    const auto hue_speed_ = decode_safe<int16_t> (data, datasize, 0);
    const auto attract_   = decode_safe<uint8_t> (data, datasize, 10);
    const auto brightness = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip       = decode_safe<uint8_t> (data, datasize, 0);
    init(lines, speed_, brightness, flip != 0);
    n_balls = clamp<uint8_t>(n_balls_, 1, MAX_BALLS);
    merge = max(0.2f, merge_ / 100.0f);
    attract = attract_ / 100.0f * 0.25f;
    hue_speed = hue_speed_ / 360.0f;
    const float span = float(hue_max) - float(hue_min);
    // a full circle : the last ball must not get the colour of the first one
    const float hue_step = fabsf(span) >= 360.0f ? span / n_balls : span / max(1, n_balls - 1);
    for (int i=0; i<n_balls; ++i)
    {
        auto & b = balls[i];
        const float a = randomRange(rand, 0.0f, TWO_PI);
        b.v = randomRange(rand, 3.0f, 5.5f);
        b.vx = b.v * fcos(a);
        b.vy = b.v * fsin(a);
        b.x = randomRange(rand, -0.8f, 0.8f) * grid->hw;
        b.y = randomRange(rand, -0.8f, 0.8f) * grid->hh;
        b.r = radius / 100.0f * randomRange(rand, 0.8f, 1.2f);
        b.hue = (hue_min + i * hue_step) / 360.0f;
    }
    ESP_LOGI("Blobs", "Blobs animation : speed %d n_balls %d radius %d merge %d hue %d..%d hue_speed %d attract %d brightness %d flip %d",
             speed_, n_balls, radius, merge_, hue_min, hue_max, hue_speed_, attract_, brightness, flip);
}
void BlobsAnimation::move(float dt)
{
    float cx = 0.0f, cy = 0.0f;
    for (int i=0; i<n_balls; ++i) { cx += balls[i].x; cy += balls[i].y; }
    cx /= n_balls;
    cy /= n_balls;
    for (int i=0; i<n_balls; ++i)
    {
        auto & b = balls[i];
        b.vx += (cx - b.x) * attract * dt;
        b.vy += (cy - b.y) * attract * dt;
        // the pull must not change how fast a ball flies, only where to
        const float len = sqrtf(b.vx * b.vx + b.vy * b.vy);
        const float k = len > 0.0f ? b.v / len : 1.0f;
        b.vx *= k;
        b.vy *= k;
        b.x += b.vx * dt;
        b.y += b.vy * dt;
        // bounce when the edge of the ball reaches the edge of the wall
        const float mx = max(0.0f, grid->hw - b.r * 0.6f), my = max(0.0f, grid->hh - b.r * 0.6f);
        if (b.x > mx)  { b.x = mx;  b.vx = -fabsf(b.vx); }
        if (b.x < -mx) { b.x = -mx; b.vx = fabsf(b.vx); }
        if (b.y > my)  { b.y = my;  b.vy = -fabsf(b.vy); }
        if (b.y < -my) { b.y = -my; b.vy = fabsf(b.vy); }
    }
}
void BlobsAnimation::render(double t)
{
    move(min(dt * speed / 500.0f, 0.2f));
    const float drift = float(fmod(t * hue_speed, 1.0));
    float cr[MAX_BALLS], cg[MAX_BALLS], cb[MAX_BALLS];
    for (int j=0; j<n_balls; ++j) hue_to_rgb(balls[j].hue + drift, cr[j], cg[j], cb[j]);
    const float k = merge;
    const float far = 12.0f * k + BLOBS_EDGE;       // too far to matter

    const Grid2D::Point* p = grid->points;
    for (int i=0; i<grid->count; ++i, ++p)
    {
        const float X = p->x, Y = p->y;
        float sw = 0.0f, r = 0.0f, g = 0.0f, b = 0.0f;
        for (int j=0; j<n_balls; ++j)
        {
            const float dx = X - balls[j].x, dy = Y - balls[j].y;
            const float d = sqrtf(dx * dx + dy * dy) - balls[j].r;
            if (d > far) continue;
            float w = expf(min(-d / k, 25.0f));     // limited : w^3 must fit in a float
            sw += w;
            // the colour changes over a much shorter distance than the shape : merged balls
            // keep their own colours, only the seam between them is blended
            w *= w * w;
            r += w * cr[j]; g += w * cg[j]; b += w * cb[j];
        }
        if (sw <= 0.0f) continue;
        // smooth minimum of the distances to the surfaces : < 0 inside the (merged) shape
        const float D = -k * logf(sw);
        float v = 0.5f - D / BLOBS_EDGE;
        if (v <= 0.0f) continue;
        v = v >= 1.0f ? 1.0f : v * v * (3.0f - 2.0f * v);
        // colours blended by the influence of each ball, kept as vivid as a single colour
        const float m = max(r, max(g, b));
        if (m <= 0.0f) continue;
        const float s = v * 255.0f / m;
        put(p->idx, r * s, g * s, b * s);
    }
}

// ------------------------------------------------------------------------------------
// game of life
// ------------------------------------------------------------------------------------
namespace
{
constexpr float LIFE_GEN_S = 0.25f;     // seconds per generation at speed 500
struct LifeRule { uint16_t born, survive; };
// B3/S234, B3/S1234, classic B3/S23
const LifeRule LIFE_RULES[LifeAnimation::NUM_RULES] = {
    { 1 << 3, (1 << 2) | (1 << 3) | (1 << 4) },
    { 1 << 3, (1 << 1) | (1 << 2) | (1 << 3) | (1 << 4) },
    { 1 << 3, (1 << 2) | (1 << 3) } };
inline int randomInt(RandomGenerator* rand, int a, int b)       // a..b
{
    return a + int(rand->make_random() % uint32_t(b - a + 1));
}
}
LifeAnimation::LifeAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator* rand_) :
    FieldAnimation(strip), rand(rand_)
{
    const auto speed_     = decode_safe<uint16_t>(data, datasize, 500);
    const auto rule       = decode_safe<uint8_t> (data, datasize, 0);
    const auto max_age_   = decode_safe<uint8_t> (data, datasize, 30);
    const auto hue_min_   = decode_safe<uint16_t>(data, datasize, 60);
    const auto hue_max_   = decode_safe<uint16_t>(data, datasize, 260);
    min_density           = decode_safe<uint8_t> (data, datasize, 25);
    max_density           = decode_safe<uint8_t> (data, datasize, 33);
    const auto fade_ms_   = decode_safe<uint16_t>(data, datasize, 150);
    const auto wrap_      = decode_safe<uint8_t> (data, datasize, 1);
    const auto brightness = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip       = decode_safe<uint8_t> (data, datasize, 0);
    init(lines, speed_, brightness, flip != 0);
    max_age = clamp<uint8_t>(max_age_, 2, 250);
    hue_min = hue_min_ / 360.0f;
    hue_max = hue_max_ / 360.0f;
    fade_ms = fade_ms_;
    wrap = wrap_ != 0;
    born_mask = LIFE_RULES[rule % NUM_RULES].born;
    survive_mask = LIFE_RULES[rule % NUM_RULES].survive;

    W = grid->cols;
    H = grid->rows;
    age  = new uint8_t[W * H]();
    next = new uint8_t[W * H]();
    life = new uint8_t[W * H];
    for (int i=0; i<W*H; ++i) life[i] = 1;
    sow(0.4f, true);
    // every lamp shows the nearest cell (shorter strips are stretched, see Grid2D)
    lamp_cell = new uint16_t[grid->count];
    cur = new float[grid->count * 3]();
    for (int i=0; i<grid->count; ++i)
    {
        const auto & p = grid->points[i];
        lamp_cell[i] = p.col * H + min(H - 1, int(p.row + 0.5f));
    }
    ESP_LOGI("Life", "Life animation : speed %d rule %d max_age %d hue %d..%d density %d..%d fade_ms %d wrap %d brightness %d flip %d",
             speed_, rule, max_age, hue_min_, hue_max_, min_density, max_density, fade_ms_, wrap_, brightness, flip);
}
LifeAnimation::~LifeAnimation()
{
    delete[] age;
    delete[] next;
    delete[] life;
    delete[] lamp_cell;
    delete[] cur;
}
int LifeAnimation::lifespan()
{
    return randomInt(rand, max(1, max_age / 2), max_age);
}
int LifeAnimation::alive() const
{
    int n = 0;
    for (int i=0; i<W*H; ++i) n += age[i] != 0;
    return n;
}
void LifeAnimation::sow(float p, bool any_age)
{
    for (int i=0; i<W*H; ++i)
    {
        if (age[i] == 0 && random01(rand) < p)
        {
            life[i] = lifespan();
            age[i] = any_age ? randomInt(rand, 1, life[i]) : 1;
        }
    }
}
void LifeAnimation::nextGeneration()
{
    // too crowded : only some of the cells that should be born are
    const float over = alive() * 100.0f / (W * H) - max_density;
    const float birth_p = over <= 0.0f ? 1.0f : max(0.2f, 1.0f - over * 0.12f);
    for (int x=0; x<W; ++x)
    {
        for (int y=0; y<H; ++y)
        {
            int n = 0;
            for (int dx=-1; dx<=1; ++dx)
            {
                for (int dy=-1; dy<=1; ++dy)
                {
                    if (dx == 0 && dy == 0) continue;
                    int xx = x + dx, yy = y + dy;
                    if (wrap) {
                        xx = (xx + W) % W;
                        yy = (yy + H) % H;
                    } else if (xx < 0 || xx >= W || yy < 0 || yy >= H) {
                        continue;
                    }
                    n += cell(age, xx, yy) != 0;
                }
            }
            const int a = cell(age, x, y);
            uint8_t v = 0;
            if (a)
            {
                if (((survive_mask >> n) & 1) && a + 1 <= cell(life, x, y)) v = a + 1;
            }
            else if (((born_mask >> n) & 1) && (birth_p >= 1.0f || random01(rand) < birth_p))
            {
                v = 1;
                cell(life, x, y) = lifespan();
            }
            cell(next, x, y) = v;
        }
    }
    uint8_t* tmp = age; age = next; next = tmp;
    const float d = alive() * 100.0f / (W * H);
    if (d < min_density) {
        sow((min_density - d) / 100.0f + 0.03f, false);
    }
}
void LifeAnimation::render(double)
{
    wait -= dt * speed / 500.0f;
    int steps = 0;
    while (wait <= 0.0f && steps < 4)
    {
        wait += LIFE_GEN_S;
        if (!first) nextGeneration();
        ++steps;
    }
    if (wait <= 0.0f) wait = LIFE_GEN_S;
    first = false;

    const float k = fade_ms <= 0.0f ? 1.0f : 1.0f - expf(-dt * 1000.0f / fade_ms);
    for (int i=0; i<grid->count; ++i)
    {
        const int c = lamp_cell[i];
        float tr = 0.0f, tg = 0.0f, tb = 0.0f;
        const int a = age[c];
        if (a)
        {
            // 0 = newborn .. 1 = about to die
            const float f = min(1.0f, float(a - 1) / max(1, life[c] - 1));
            hue_to_rgb(hue_min + (hue_max - hue_min) * f, tr, tg, tb);
            // newborn : bright and a little pale, old : dark and saturated
            const float s = 0.55f + 0.45f * min(1.0f, f * 4.0f);
            const float x = 1.0f - 0.88f * f;
            const float v = x * sqrtf(x);
            const float white = 255.0f * (1.0f - s);
            tr = v * (white + s * tr); tg = v * (white + s * tg); tb = v * (white + s * tb);
        }
        float* p = cur + i * 3;
        p[0] += (tr - p[0]) * k; p[1] += (tg - p[1]) * k; p[2] += (tb - p[2]) * k;
        put(grid->points[i].idx, p[0], p[1], p[2]);
    }
}

// ------------------------------------------------------------------------------------
// aurora
// ------------------------------------------------------------------------------------
namespace
{
// colour along the ray : lower edge -> end of the tail
const ColorStop AURORA_COLORS[] = { {0,{40,255,90}}, {64,{0,230,120}}, {140,{0,120,200}}, {204,{110,20,200}}, {255,{150,0,120}} };
struct AuroraLayer { float f1,f2,w1,w2; };
const AuroraLayer AURORA_LAYERS[2] = { {0.55f, 0.23f, 0.50f, 0.31f}, {0.37f, 0.71f, -0.33f, 0.43f} };
}
AuroraAnimation::AuroraAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator*) :
    FieldAnimation(strip)
{
    const auto speed_     = decode_safe<uint16_t>(data, datasize, 500);
    const auto brightness = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip       = decode_safe<uint8_t> (data, datasize, 0);
    init(lines, speed_, brightness, flip != 0);
    gain *= 1.6f;
    curtains = new Curtain[grid->cols * 2];
    makeLut(AURORA_COLORS, 5);
    ESP_LOGI("Aurora", "Aurora animation : speed %d brightness %d flip %d", speed_, brightness, flip);
}
AuroraAnimation::~AuroraAnimation()
{
    delete[] curtains;
}
void AuroraAnimation::render(double t)
{
    const float rows = grid->rows;
    // every column is one ray of the curtain : position of the lower edge, intensity, length
    for (int l=0; l<2; ++l)
    {
        const auto & L = AURORA_LAYERS[l];
        const float a1 = phase(t, fabsf(L.w1)) * (L.w1 < 0 ? -1.0f : 1.0f);
        const float a2 = phase(t, L.w2);
        const float a3 = phase(t, L.w2 * 1.7);
        const float a4 = phase(t, fabsf(L.w1) * 0.8) * (L.w1 < 0 ? -1.0f : 1.0f);
        const float a5 = phase(t, 0.21);
        for (int c=0; c<grid->cols; ++c)
        {
            auto & cu = curtains[c * 2 + l];
            cu.edge = rows * (0.62f + 0.20f * l) + 4.5f * fsin(c * L.f1 + a1 + l) + 2.5f * fsin(c * L.f2 - a2);
            const float inten = 0.55f + 0.45f * fsin(c * 0.9f * L.f1 - a3 + 2 * l) * fsin(c * L.f2 * 1.3f + a4);
            cu.inten = max(0.0f, inten) * (l == 0 ? 1.0f : 0.6f);
            cu.length = rows * (0.45f + 0.25f * fsin(c * 0.4f + a5 + 3 * l));
        }
    }
    const float shimmer = phase(t, 3.0);

    const Grid2D::Point* p = grid->points;
    for (int i=0; i<grid->count; ++i, ++p)
    {
        float r = 0, g = 0, b = 0;
        for (int l=0; l<2; ++l)
        {
            const auto & cu = curtains[p->col * 2 + l];
            const float d = cu.edge - p->row;      // distance above the lower edge
            if (d < -1.5f) continue;
            float v = d < 0 ? clamp01((d + 1.5f) / 1.5f) : exp_neg(d / cu.length * 2.2f);
            // fine vertical shimmer
            v *= cu.inten * (0.8f + 0.2f * fsin(p->row * 1.7f + p->col * 2.1f + shimmer));
            const RGB & col = lut[min(255, int(clamp01(d / cu.length) * 255.0f))];
            r += col.r * v; g += col.g * v; b += col.b * v;
        }
        put(p->idx, r, g, b);
    }
}
}
