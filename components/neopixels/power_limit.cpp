#include <cstring>
#include <power_limit.hpp>

namespace Neopixel
{
namespace PowerLimit
{
static uint32_t sum_channels(const RGB* pixels, int count)
{
    uint32_t sum = 0;
    for (int i=0; i<count; ++i) {
        sum += pixels[i].r + pixels[i].g + pixels[i].b;
    }
    return sum;
}
static uint32_t colour_mA(uint32_t sum) { return sum * CHANNEL_CURRENT_MA / 255; }

uint32_t estimate_mA(const RGB* pixels, int count)
{
    return count * IDLE_CURRENT_MA + colour_mA(sum_channels(pixels, count));
}
uint32_t apply(const RGB* src, RGB* dst, int count, uint32_t max_mA)
{
    const uint32_t idle = count * IDLE_CURRENT_MA;
    const uint32_t budget = max_mA > idle ? max_mA - idle : 0;
    const uint32_t wanted = colour_mA(sum_channels(src, count));
    if (wanted <= budget) {
        memcpy(dst, src, count * sizeof(RGB));
        return 256;
    }
    const uint32_t scale = budget * 256 / wanted;   // < 256
    for (int i=0; i<count; ++i) {
        dst[i].r = (src[i].r * scale) >> 8;
        dst[i].g = (src[i].g * scale) >> 8;
        dst[i].b = (src[i].b * scale) >> 8;
    }
    return scale;
}
}
}
