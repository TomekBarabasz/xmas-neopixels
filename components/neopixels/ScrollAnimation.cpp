#include <cstdint>
#include <cmath>
#include <cstring>
#include <color.hpp>
#include <led_strip.hpp>
#include <collections.hpp>
#include <utils.hpp>
#include <math_utils.hpp>
#include <random.hpp>
#ifndef UNIT_TEST
 #include <esp_log.h>
#else
 #define ESP_LOGI(tag,format,...)
#endif
#include <Grid2D.hpp>
#include <font_data.hpp>
#include <ScrollAnimation.hpp>

namespace Neopixel
{
namespace
{
constexpr float TWO_PI = 6.2831853f;
const char DEFAULT_TEXT[] = "WESOLYCH SWIAT!  ";
constexpr int SPACE_WIDTH = 3;

inline float fsin(float x)
{
    return sin_16b(uint16_t(int32_t(x * (65536.0f / TWO_PI)))) * (1.0f / 32767.0f);
}
inline float phase(double t, double w)
{
    return float(fmod(t * w, double(TWO_PI)));
}
inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

struct Color { float r,g,b; };

// h : any value, 1.0 = full turn; s,v : 0..1
Color hsv(float h, float s, float v)
{
    h -= floorf(h);
    h *= 6.0f;
    const int i = int(h);
    const float f = h - i;
    v *= 255.0f;
    const float p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
    switch (i % 6)
    {
        case 0:  return {v,t,p};
        case 1:  return {q,v,p};
        case 2:  return {p,v,t};
        case 3:  return {p,q,v};
        case 4:  return {t,p,v};
        default: return {v,p,q};
    }
}
// colour of the text inside one glyph : top -> bottom
const ColorStop CHROME[] = { {0,{20,40,255}}, {107,{150,220,255}}, {128,{255,255,255}}, {133,{120,40,0}}, {255,{255,220,0}} };
const ColorStop FIRE[]   = { {0,{255,255,180}}, {89,{255,200,0}}, {178,{255,60,0}}, {255,{150,0,0}} };
// colour along the text
const ColorStop XMAS[]   = { {0,{255,0,0}}, {77,{255,0,0}}, {128,{255,255,255}}, {178,{0,220,0}}, {255,{0,220,0}} };
}

ScrollAnimation::ScrollAnimation(LedStrip *strip, int datasize, void *data, const Strips* lines, RandomGenerator* rand) :
    FieldAnimation(strip)
{
    const auto speed_     = decode_safe<uint16_t>(data, datasize, 500);
    const auto font       = decode_safe<uint8_t> (data, datasize, 1);
    const auto spacing    = decode_safe<uint8_t> (data, datasize, 2);
    const auto zoom_      = decode_safe<uint16_t>(data, datasize, 0);
    const auto width      = decode_safe<uint16_t>(data, datasize, 100);
    const auto wave_      = decode_safe<uint8_t> (data, datasize, 3);
    const auto wave_len_  = decode_safe<uint8_t> (data, datasize, 24);
    const auto wave_speed_= decode_safe<uint16_t>(data, datasize, 100);
    color                 = decode_safe<uint8_t> (data, datasize, 0);
    const auto hue_min_   = decode_safe<uint16_t>(data, datasize, 0);
    const auto hue_max_   = decode_safe<uint16_t>(data, datasize, 360);
    const auto hue_inc_   = decode_safe<int8_t>  (data, datasize, 20);
    const auto hue_speed_ = decode_safe<int16_t> (data, datasize, 100);
    bg                    = decode_safe<uint8_t> (data, datasize, 1);
    smooth                = decode_safe<uint8_t> (data, datasize, 1);
    const auto fade_ms_   = decode_safe<uint16_t>(data, datasize, 60);
    const auto brightness = decode_safe<uint8_t> (data, datasize, 100);
    const auto flip       = decode_safe<uint8_t> (data, datasize, 0);
    int text_len          = decode_safe<uint8_t> (data, datasize, 0);
    text_len = min(text_len, min(datasize, MAX_TEXT));

    // the base class keeps real time for us, the scrolling speed is handled here
    init(lines, 500, brightness, flip != 0);

    const uint8_t* font_data = font == 1 ? FONT_BOLD : FONT_5X7;
    if (text_len > 0) buildColumns(reinterpret_cast<const char*>(data), text_len, font_data, spacing);
    else              buildColumns(DEFAULT_TEXT, sizeof(DEFAULT_TEXT) - 1, font_data, spacing);

    wave = wave_;
    wave_len = max<uint8_t>(1, wave_len_);
    wave_speed = wave_speed_ / 100.0f;
    // zoom = 0 : as big as possible - the letters plus the wave fill the whole height
    zoom = zoom_ > 0 ? zoom_ / 100.0f : max(1.0f, (grid->rows - 2.0f * wave) / font_h);
    // the letters keep their proportions when they grow :
    // 2 lamps per font row <-> 1 column of lamps per font column
    hz = max(0.25f, zoom / 2.0f * width / 100.0f);
    scroll_speed = 7.0f * speed_ / 500.0f;

    float hi = hue_max_;
    hue_min = hue_min_;
    if (hi < hue_min) hi += 360.0f;         // range going through red
    hue_span = hi - hue_min;
    hue_inc = hue_inc_;
    hue_speed = hue_speed_;
    fade_ms = fade_ms_;

    switch (color)
    {
        case 1: makeLut(CHROME, 5); break;
        case 3: makeLut(FIRE, 4); break;
        case 4: makeLut(XMAS, 5); break;
        default: break;
    }
    shown = new float[grid->count * 3];
    memset(shown, 0, grid->count * 3 * sizeof(float));
    wave_offset = new float[grid->cols];
    for (auto & s : stars)
    {
        const uint32_t r = rand->make_random();
        s.row = (r & 0xFF) % grid->rows;
        s.speed = 1.5f + ((r >> 8) & 0xFF) * (5.5f / 255.0f);
        s.phase = ((r >> 16) & 0xFF) * (50.0f / 255.0f);
    }
    ESP_LOGI("Scroll", "Scroll animation : speed %d font %d zoom %d width %d wave %d color %d bg %d fade_ms %d, %d text columns",
             speed_, font, zoom_, width, wave_, color, bg, fade_ms_, n_columns);
}
ScrollAnimation::~ScrollAnimation()
{
    delete[] columns;
    delete[] shown;
    delete[] wave_offset;
}
/* text -> columns. Proportional : empty columns around a glyph are skipped, <spacing> empty
   columns after every glyph, ' ' is SPACE_WIDTH wide. The text starts with an empty screen. */
void ScrollAnimation::buildColumns(const char* text, int length, const uint8_t* font, uint8_t spacing)
{
    const uint8_t w = font[2], first = font[4], count = font[5];
    const uint8_t* glyphs = font + 6;
    font_h = font[3];

    columns = new uint8_t[grid->cols + length * (max<int>(w, SPACE_WIDTH) + spacing)];
    int n = 0;
    for (int i=0; i<grid->cols; ++i) columns[n++] = 0;
    for (int i=0; i<length; ++i)
    {
        uint8_t ch = uint8_t(text[i]);
        if (ch >= first + count && ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';   // font without lower case
        if (ch < first || ch >= first + count) ch = '?';
        const uint8_t* g = glyphs + (ch - first) * w;
        int a = 0, b = w;
        while (b > 0 && g[b-1] == 0) --b;
        while (a < b && g[a] == 0) ++a;
        if (a == b) {
            for (int k = spacing; k < SPACE_WIDTH; ++k) columns[n++] = 0;
        } else {
            for (int k = a; k < b; ++k) columns[n++] = g[k];
        }
        for (int k = 0; k < spacing; ++k) columns[n++] = 0;
    }
    n_columns = n;
}
// how much of the vertical span y0..y1 (in font rows) is lit in text column tc
float ScrollAnimation::coverage(int tc, float y0, float y1) const
{
    const uint8_t bits = columns[tc % n_columns];
    if (!bits) return 0.0f;
    float cov = 0.0f;
    const int r0 = max(0, int(floorf(y0)));
    const int r1 = min(int(font_h), int(floorf(y1)) + 1);
    for (int r = r0; r < r1; ++r)
    {
        if (bits >> r & 1) cov += min(y1, float(r + 1)) - max(y0, float(r));
    }
    return cov / (y1 - y0);
}
// degrees -> hue (1.0 = full turn) inside hue_min .. hue_min + hue_span, swept back and forth
float ScrollAnimation::hueInRange(float deg) const
{
    if (hue_span >= 360.0f) return deg / 360.0f;
    if (hue_span <= 0.0f) return hue_min / 360.0f;
    float x = fmodf(deg, 2 * hue_span);
    if (x < 0) x += 2 * hue_span;
    return (hue_min + (x <= hue_span ? x : 2 * hue_span - x)) / 360.0f;
}
void ScrollAnimation::render(double t)
{
    pos += double(dt) * scroll_speed / hz;
    // position inside the text. The part cut off by the wrap is given back to the colours
    // below, so they do not jump when the text starts again
    const double whole = floor(pos / n_columns) * n_columns;
    float p0 = float(pos - whole);
    if (!smooth) p0 = floorf(p0 * hz) / hz;        // steps of one column of lamps

    // per frame constants, reduced in double so nothing degrades after many hours
    const float hue_period = hue_span >= 360.0f ? 360.0f : (hue_span > 0.0f ? 2 * hue_span : 360.0f);
    const float hue_time = float(fmod(t * hue_speed, double(hue_period)));
    const float hue_text = float(fmod(whole * hue_inc, double(hue_period)));
    const float xmas_shift = float(fmod(whole * 0.045 + t * 0.3, 1.0));
    const float bg_wobble = 3.0f * fsin(phase(t, 0.7));
    const float bg_hue = float(fmod(t * 0.05, 1.0));
    const float wave_ph = phase(t, 2.5 * wave_speed);
    for (int c=0; c<grid->cols; ++c)
    {
        // the sine offset follows the screen column, the text slides through it
        wave_offset[c] = grid->hh + wave * fsin(c * TWO_PI / wave_len + wave_ph);
    }
    float star_x[NUM_STARS];
    if (bg == 2)
    {
        for (int i=0; i<NUM_STARS; ++i)
            star_x[i] = float(fmod(stars[i].phase + t * stars[i].speed, double(grid->cols + 6))) - 3.0f;
    }
    // every lamp glides from its current colour towards the target one; depends only on the
    // frame time, not on the scrolling speed
    const float k = fade_ms > 0.0f ? 1.0f - expf(-dt * 1000.0f / fade_ms) : 1.0f;
    const float half = 0.5f / zoom;
    const float inv_hz = 1.0f / hz;
    const float fh = font_h;

    const Grid2D::Point* p = grid->points;
    float* o = shown;
    for (int i=0; i<grid->count; ++i, ++p, o += 3)
    {
        const float row = p->row;
        const int c = p->col;
        // background
        Color target = {0,0,0};
        if (bg == 1)
        {
            const float v = 0.5f + 0.5f * fsin(row * 0.45f + bg_wobble);
            target = hsv(row * 0.012f + bg_hue, 1.0f, 0.10f * v * v);
        }
        else if (bg == 2)
        {
            const int irow = int(row + 0.5f);
            for (int s=0; s<NUM_STARS; ++s)
            {
                if (stars[s].row != irow) continue;
                const float d = fabsf(star_x[s] - c);
                if (d < 1.0f) target = { 60 * (1 - d), 60 * (1 - d), 60 * (1 - d) };
            }
        }
        // text
        const float fy = (row - wave_offset[c]) / zoom + fh * 0.5f;    // font row at the centre of the lamp
        if (fy + half > 0.0f && fy - half < fh)
        {
            // the lamp column shows the text columns u0..u1 : average of what is lit there
            const float u0 = p0 + c * inv_hz;
            const float u1 = u0 + inv_hz;
            float cov = 0.0f;
            for (int tc = int(floorf(u0)); tc <= int(floorf(u1)); ++tc)
            {
                const float w = min(u1, float(tc + 1)) - max(u0, float(tc));
                if (w > 1e-6f) cov += w * coverage(tc, fy - half, fy + half);
            }
            cov = min(1.0f, cov * hz * 1.25f);
            if (cov > 0.0f)
            {
                const float fr = fy / fh;                 // 0..1 inside the glyph
                const float u = (u0 + u1) * 0.5f;         // text column
                Color tc_color;
                switch (color)
                {
                    case 1:
                    case 3: {
                        const RGB & l = lut[int(clamp01(fr) * 255.0f)];
                        tc_color = { float(l.r), float(l.g), float(l.b) };
                        break;
                    }
                    case 2:
                        tc_color = hsv(hueInRange(u * hue_inc + hue_text - hue_time), 1.0f, 1.0f);
                        break;
                    case 4: {
                        const RGB & l = lut[int((u * 0.045f + xmas_shift) * 256.0f) & 255];
                        tc_color = { float(l.r), float(l.g), float(l.b) };
                        break;
                    }
                    default:
                        tc_color = hsv(hueInRange(fr * fh * hue_inc + hue_time), 1.0f, 1.0f);
                        break;
                }
                target.r += (tc_color.r - target.r) * cov;
                target.g += (tc_color.g - target.g) * cov;
                target.b += (tc_color.b - target.b) * cov;
            }
        }
        o[0] += (target.r - o[0]) * k;
        o[1] += (target.g - o[1]) * k;
        o[2] += (target.b - o[2]) * k;
        put(p->idx, o[0], o[1], o[2]);
    }
}
}
