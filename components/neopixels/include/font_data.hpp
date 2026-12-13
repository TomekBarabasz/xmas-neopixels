#pragma once
#include <cstdint>

namespace Neopixel
{
// bitmap fonts, see python/make_font.py for the format
extern const uint8_t FONT_5X7[];    // thin 5x7, ' ' .. '~'
extern const uint8_t FONT_BOLD[];   // bold, up to 7x7, ' ' .. '_' (upper case only)
}
