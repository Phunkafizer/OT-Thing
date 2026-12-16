#pragma once

#include <Arduino.h>

enum class ButtonEvent : uint8_t {
    NONE = 0,
    SHORT_PRESS,
    LONG_PRESS
};

class EncoderDriver {
public:
    void begin();
    int32_t readDelta();
    ButtonEvent pollButton();

private:
    static void IRAM_ATTR isrHandler();
    static volatile int32_t _rawSteps;
    static volatile uint8_t _lastState;

    int32_t _consumedDetents = 0;
    bool _btnDown = false;
    bool _longFired = false;
    uint32_t _btnDownMs = 0;
    uint32_t _lastDebounceMs = 0;
    bool _lastRawBtn = false;
};
