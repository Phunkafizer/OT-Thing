#pragma once

#include <Arduino.h>
#include "hw_config.h"
#if !defined(TARGET_M5STACK_DIAL)
#include <esp32-hal-rmt.h>
#endif

enum class AmbientState : uint8_t {
    OFF,
    IDLE,
    FLAME,
    DHW,
    COOLING,
    FAULT,
    SETUP_AP,
    OFFLINE
};

class AmbientLeds {
public:
    void begin();
    void setBrightness(uint8_t brightness);
    void flashFeedback(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs = 600);
    void tickClick();
    void update(AmbientState state);

private:
#if !defined(TARGET_M5STACK_DIAL)
    static constexpr uint32_t RMT_FREQ_HZ = 10000000; // 10 MHz (100 ns/tick)
    static constexpr uint16_t nsToTicks(uint32_t ns) { return (uint16_t)(ns / 100); }
    void show(uint8_t r, uint8_t g, uint8_t b);
    rmt_data_t _buf[hw::NUM_RGB_LEDS * 24] = {};
#endif

    uint8_t _brightness = 90;
    uint32_t _lastUpdateMs = 0;

    bool _feedbackActive = false;
    uint32_t _feedbackUntilMs = 0;
    uint8_t _fbR = 0, _fbG = 0, _fbB = 0;
};
