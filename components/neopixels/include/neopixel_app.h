namespace NeopixelApp
{
ESP_EVENT_DECLARE_BASE(NEOPIXEL_EVENTS);
esp_event_loop_handle_t create_event_loop();
extern "C" void neopixel_main(void*);
// A complete command (as received over TCP) executed at startup instead of the built-in animation.
// The data must stay valid; call it before neopixel_main starts.
void set_startup_command(const void* command, size_t size);
// Brighter frames are dimmed so the lamps never take more than this; 0 = no limit.
// Can be called at any time. Changed at runtime with CmdSetMaxCurrent.
constexpr uint32_t DEFAULT_MAX_CURRENT_MA = 6000;
constexpr uint32_t MIN_MAX_CURRENT_MA = 1000;
void set_max_current(uint32_t max_mA);
enum Commands
{
    CmdSet,
    CmdStartAnimation,
    CmdReconfigure,
    CmdStopAnimation,   // no arguments : stops the animation and switches all lamps off
    CmdSetMaxCurrent    // H : capacity of the power supply for the lamps [mA], 0 = no limit
};
struct CmdSetArgs
{
    uint16_t num_parts;
    uint8_t  refresh;   //0:no refresh, 1:refresh w/o wait 2:refresh with wait
    struct Part
    {
        uint8_t r,g,b;
        uint16_t first, count;
    } parts[1];
};
struct CmdStartAnimationArgs
{
    uint32_t animation_id;
    uint8_t animation_prms[1];
};
struct CmdReconfigureArgs
{
    uint8_t num_segments;
    struct Segment
    {
        uint16_t num_leds;
        uint8_t strip_type;
        uint8_t gpio_num;
        uint8_t rmt_channel;
        uint8_t rmt_mem_block_num;
    } segments[1];
};
}
