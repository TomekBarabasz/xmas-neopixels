#pragma once
#include <cstdint>

namespace Neopixel
{
struct RGB;
struct HSV;
struct LedStripConfig;
struct LedStrip
{
    static LedStrip* create(const LedStripConfig&);
    virtual int getLength() const = 0;
    virtual RGB* getBuffer() = 0;
    virtual void setPixelsRGB(int first, int num, const RGB*) = 0;
    virtual void fillPixelsRGB(int first, int num, const RGB&) = 0;
    virtual void setPixelsHSV(int first, int num, const HSV*) = 0;
    virtual void refresh(bool wait=false) = 0;
    virtual void copyFrontToBack() = 0;
    virtual bool waitReady(uint32_t timeout_ms) = 0;
    virtual void release() = 0;
    // limit of the current drawn by the lamps, brighter frames are dimmed; 0 = no limit
    virtual void setMaxCurrent(uint32_t /*max_mA*/) {}
protected:
    virtual ~LedStrip(){}
};
}