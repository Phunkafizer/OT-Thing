#pragma once

#include <Arduino.h>

enum class TouchEventType : uint8_t {
    NONE = 0,
    TAP,
    SWIPE_LEFT,
    SWIPE_RIGHT,
    SWIPE_UP,
    SWIPE_DOWN
};

struct TouchEvent {
    TouchEventType type = TouchEventType::NONE;
    int16_t x = 0;
    int16_t y = 0;
};

class TouchDriver {
public:
    void begin();
    TouchEvent poll();

private:
    bool readRaw(int16_t &x, int16_t &y);

    bool _touching = false;
    int16_t _startX = 0;
    int16_t _startY = 0;
    int16_t _lastX = 0;
    int16_t _lastY = 0;
    uint32_t _startMs = 0;
    uint32_t _lastPollMs = 0;
};
