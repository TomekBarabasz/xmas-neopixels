#include <stdint.h>
#include <driver/gpio.h>
#include <driver/rmt_tx.h>
#include <esp_event.h>
#include <color.hpp>
#include <led_strip.hpp>

namespace Neopixel
{
struct RMTDriverConfig
{
    gpio_num_t gpio;
    // number of RMT memory blocks (SOC_RMT_MEM_WORDS_PER_CHANNEL symbols each);
    // the TX channel itself is allocated automatically by the driver
    int mem_block_num;
};

enum class SegmentType { WS2811,WS2812 };
enum class DriverType { RMT, I2C, BITBANG };
struct LedSegmentConfig
{
    int num_leds;
    SegmentType strip;
    DriverType driver;
    void* driver_config;
};
struct LedStripConfig
{
    int num_buffers;
    int num_segments;
    //LedSegmentConfig segments[];
    LedSegmentConfig *segments;
};
}
