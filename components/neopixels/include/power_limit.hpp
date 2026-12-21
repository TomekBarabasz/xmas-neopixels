#pragma once
#include <cstdint>
#include <color.hpp>

// Keeps the current drawn by the lamps below the capacity of the power supply :
// a frame that would need more is dimmed as a whole, darker frames are not changed.
namespace Neopixel
{
namespace PowerLimit
{
// one colour of a lamp at full brightness; a white lamp takes 3 times as much
constexpr uint32_t CHANNEL_CURRENT_MA = 20;
// a lamp that is switched off
constexpr uint32_t IDLE_CURRENT_MA = 1;

// estimated current of a frame
uint32_t estimate_mA(const RGB* pixels, int count);
// copies src to dst, dimmed when the frame needs more than max_mA. Returns the applied scale, 256 = unchanged
uint32_t apply(const RGB* src, RGB* dst, int count, uint32_t max_mA);
}
}
