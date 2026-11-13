#pragma once
#include <Arduino.h>
#include "esp32-hal-rmt.h" // new RMT driver; legacy driver/rmt.h conflicts with the Arduino core (RGB_BUILTIN) and aborts at boot

class LedBase {
public:
    virtual void init() = 0;
    virtual void loop() = 0;
};


class LedDiscrete: public LedBase {
public:
    void init() override;
    void loop() override;
};

class LedRgb: public LedBase {
private:
    void show();
    static constexpr uint32_t RMT_FREQ_HZ = 40000000; // 1 tick = 25ns
    constexpr uint32_t ns_to_ticks(uint32_t ns) {
        return ns * (RMT_FREQ_HZ / 1000000) / 1000;
    }
    static constexpr uint8_t NUM_LEDS = 3;
    static constexpr uint32_t T0H = 500;
    static constexpr uint32_t T0L = 2000;
    static constexpr uint32_t T1H = 1200;
    static constexpr uint32_t T1L = 1300;
    struct Pixel {
        uint8_t r;
        uint8_t g;
        uint8_t b;
    } pixels[NUM_LEDS];
    rmt_data_t ledbuf[NUM_LEDS * 24];
public:
    void init() override;
    void loop() override;
    void setTest(const bool value);
};

extern LedRgb ledRgb;
