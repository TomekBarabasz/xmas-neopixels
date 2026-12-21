#include <stdio.h>
#include <string.h>
#include <tuple>
#include <new>
#include "freertos/FreeRTOS.h"
#include <esp_log.h>
#include <neopixel.h>
#include <neopixel_drv.h>
#include <math_utils.hpp>
#include <power_limit.hpp>

using namespace Neopixel;
using namespace NeopixelDrv;

namespace NeopixelDrv
{
static const char *TAG = "neopixel_drv";
// 40MHz counter clock (same as legacy driver with clk_div = 2)
static constexpr uint32_t RMT_RESOLUTION_HZ = 40 * 1000 * 1000;

static const Timing& get_timing(SegmentType type)
{
    static const Timing ws2811 { 500, 2000, 1200, 1300, 500 };
    static const Timing ws2812 { 350, 1000, 1000,  350, 280 };
    switch(type) {
        default:
        case SegmentType::WS2811: return ws2811;
        case SegmentType::WS2812: return ws2812;
    }
}

struct RMT : public Driver
{
    RMT(gpio_num_t gpio_port, int mem_block_num, SegmentType segType)
    {
        rmt_tx_channel_config_t config = {};
        config.gpio_num = gpio_port;
        config.clk_src = RMT_CLK_SRC_DEFAULT;
        config.resolution_hz = RMT_RESOLUTION_HZ;
        config.mem_block_symbols = mem_block_num * SOC_RMT_MEM_WORDS_PER_CHANNEL;
        config.trans_queue_depth = 4;
        ESP_ERROR_CHECK(rmt_new_tx_channel(&config, &tx_channel));
        ESP_LOGI(TAG, "rmt_new_tx_channel done");

        initEncoder(segType);
        ESP_LOGI(TAG, "initEncoder done");

        ESP_ERROR_CHECK(rmt_enable(tx_channel));
        ESP_LOGI(TAG, "rmt_enable done");
    }
    void initEncoder(SegmentType segType)
    {
        const Timing& tm = get_timing(segType);
        // ns -> ticks
        const float ratio = (float)RMT_RESOLUTION_HZ / 1e9f;
        const auto t0h_ticks = (uint16_t)(ratio * tm.T0H_NS);
        const auto t0l_ticks = (uint16_t)(ratio * tm.T0L_NS);
        const auto t1h_ticks = (uint16_t)(ratio * tm.T1H_NS);
        const auto t1l_ticks = (uint16_t)(ratio * tm.T1L_NS);

        rmt_bytes_encoder_config_t enc_cfg = {};
        enc_cfg.bit0.level0 = 1;
        enc_cfg.bit0.duration0 = t0h_ticks;
        enc_cfg.bit0.level1 = 0;
        enc_cfg.bit0.duration1 = t0l_ticks;
        enc_cfg.bit1.level0 = 1;
        enc_cfg.bit1.duration0 = t1h_ticks;
        enc_cfg.bit1.level1 = 0;
        enc_cfg.bit1.duration1 = t1l_ticks;
        enc_cfg.flags.msb_first = 1;
        ESP_ERROR_CHECK(rmt_new_bytes_encoder(&enc_cfg, &encoder));
    }
    void write(int size, Neopixel::RGB* data, bool wait) override
    {
        rmt_transmit_config_t tx_cfg = {};
        tx_cfg.loop_count = 0;
        ESP_ERROR_CHECK(rmt_transmit(tx_channel, encoder, data, size * 3, &tx_cfg));
        if (wait) {
            ESP_ERROR_CHECK(rmt_tx_wait_all_done(tx_channel, -1));
        }
    }
    bool wait(uint32_t timeout_ms) override
    {
        return rmt_tx_wait_all_done(tx_channel, (int)timeout_ms) == ESP_OK;
    }
    void unload() override
    {
        ESP_ERROR_CHECK(rmt_disable(tx_channel));
        ESP_ERROR_CHECK(rmt_del_channel(tx_channel));
        ESP_ERROR_CHECK(rmt_del_encoder(encoder));
        tx_channel = nullptr;
        encoder = nullptr;
    }
    rmt_channel_handle_t tx_channel = nullptr;
    rmt_encoder_handle_t encoder = nullptr;
};
}

namespace Neopixel
{

struct SegmentInfo
{
    int num_leds;
    Driver *driver;
};

struct LedStripImpl : public LedStrip
{
    LedStripImpl(int totSize, int nSegments, SegmentInfo* segments, RGB* front, RGB* back, void* rawMem) : 
        _nSegments(nSegments), _totSize(totSize), _segments(segments), 
        _front(front), _back(back),
        _rawMem(rawMem)
    {
        _tx = new RGB[totSize];
    }
    void setMaxCurrent(uint32_t max_mA) override { _maxCurrent = max_mA; }
    int getLength() const override { return _totSize; } 
    RGB* getBuffer() override { return _back; }
    void setPixelsRGB(int first, int count, const RGB* rgb) override
    {
        count = min(count, _totSize - first);
        memcpy(_back + first, rgb, count * sizeof(RGB));
    }
    void fillPixelsRGB(int first, int count, const RGB& rgb) override
    {
        count = min(count, _totSize - first);
        auto * ptr = _back + first;
        while(count--) *ptr++ = rgb;
    }
    void setPixelsHSV(int first, int count, const HSV* hsv) override
    {
        count = min(count, _totSize - first);
        for (int i=0; i<count; ++i) {
            _back[first + i] = hsv[i].toRGB();
        }
    }
    void refresh(bool wait) override
    {
        RGB *data = _back;
        _back = _front;
        _front = data;
        if (_maxCurrent > 0)
        {
            // the dimmed copy is sent; the previous frame must be out before it is overwritten
            waitReady(1000);
            PowerLimit::apply(data, _tx, _totSize, _maxCurrent);
            data = _tx;
        }
        for (int i=0;i<_nSegments;++i)
        {
            auto & s = _segments[i];
            s.driver->write(s.num_leds, data);
            data += s.num_leds;
        }
        if (wait) {
            waitReady(1000);
        }
    }
    bool waitReady(uint32_t timeout_ms) override
    {
        bool done = true;
        for (int i=0;i<_nSegments;++i) {
            done &= _segments[i].driver->wait(timeout_ms);
        }
        return done;
    }
    void copyFrontToBack() override
    {
        memcpy(_back, _front, sizeof(RGB)*_totSize);
    }
    void release() override
    {
        for (int i=0;i<_nSegments;++i) {
            _segments[i].driver->unload();
            //TODO: remove when in-place driver new will be fixed
            delete reinterpret_cast<NeopixelDrv::RMT*>(_segments[i].driver);
        }
        delete[] _tx;
        free(_rawMem);
    }

    int _nSegments, _totSize;
    const SegmentInfo* _segments;
    RGB *_front, *_back;
    RGB *_tx = nullptr;             // frame after the current limit, this one is sent
    uint32_t _maxCurrent = 0;       // mA, 0 = no limit
    void* _rawMem;
};

static uint32_t calc_led_driver_size(DriverType type)
{
    switch(type){
        case DriverType::RMT : return sizeof(NeopixelDrv::RMT);
        default: return 0;
    }
}

static std::tuple<uint32_t,uint32_t> calc_alloc_size(const LedStripConfig& cfg)
{
    uint32_t total_alloc_size = 0;
    uint32_t total_led_count = 0;
    for (int i=0;i<cfg.num_segments;++i)
    {
        auto & segment = cfg.segments[i];
        total_led_count += segment.num_leds;
        total_alloc_size += calc_led_driver_size(segment.driver);
        total_alloc_size += sizeof(SegmentInfo);
    }
    total_alloc_size += cfg.num_buffers * sizeof(RGB) * total_led_count;
    total_alloc_size += sizeof(LedStripImpl);
    return {total_alloc_size, total_led_count};
}

static NeopixelDrv::Driver* create_driver(const LedSegmentConfig& cfg, uint8_t*& raw_mem)
{
    switch(cfg.driver) 
    {
        case DriverType::RMT: 
        {
            const auto & rmt_cfg = *reinterpret_cast<RMTDriverConfig*>(cfg.driver_config);
            auto * drv = new (raw_mem) NeopixelDrv::RMT(rmt_cfg.gpio, rmt_cfg.mem_block_num, cfg.strip);
            raw_mem += sizeof(NeopixelDrv::RMT);
            return drv;
        }
        default:
            return nullptr;
    }
}

LedStrip* LedStrip::create(const LedStripConfig& cfg)
{
    auto [total_size,total_led_count] = calc_alloc_size(cfg);
    void* raw_mem = malloc(total_size);
    memset(raw_mem, 0xcd, total_size);
    auto *next_ptr = reinterpret_cast<uint8_t*>(raw_mem);
    auto *segments = reinterpret_cast<SegmentInfo*>(next_ptr);
    next_ptr += sizeof(SegmentInfo)*cfg.num_segments;
    for (int s=0;s<cfg.num_segments;++s)
    {
        segments[s].num_leds = cfg.segments[s].num_leds;
        segments[s].driver = create_driver(cfg.segments[s], next_ptr);
    }
    RGB* front = reinterpret_cast<RGB*>(next_ptr);
    next_ptr += sizeof(RGB) * total_led_count;
    RGB *back;
    if (2==cfg.num_buffers){
        back = reinterpret_cast<RGB*>(next_ptr);
        next_ptr += sizeof(RGB) * total_led_count;
    } else{
        back = front;
    }
    return  new (next_ptr) LedStripImpl(total_led_count, cfg.num_segments, segments, front, back, raw_mem);
}
}