#include "encoder_driver.h"
#include "hw_config.h"

volatile int32_t EncoderDriver::_rawSteps = 0;
volatile uint8_t EncoderDriver::_lastState = 0;

// Quadrature state transition table
static const int8_t ENC_TABLE[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

void IRAM_ATTR EncoderDriver::isrHandler() {
    uint8_t a = (uint8_t)digitalRead(hw::PIN_ENC_A);
    uint8_t b = (uint8_t)digitalRead(hw::PIN_ENC_B);
    uint8_t state = (a << 1) | b;
    uint8_t idx = (_lastState << 2) | state;
    _rawSteps += ENC_TABLE[idx];
    _lastState = state;
}

void EncoderDriver::begin() {
    pinMode(hw::PIN_ENC_A, INPUT_PULLUP);
    pinMode(hw::PIN_ENC_B, INPUT_PULLUP);
    pinMode(hw::PIN_ENC_SW, INPUT_PULLUP);

    _lastState = ((uint8_t)digitalRead(hw::PIN_ENC_A) << 1) | (uint8_t)digitalRead(hw::PIN_ENC_B);
    _rawSteps = 0;
    _consumedDetents = 0;

    attachInterrupt(digitalPinToInterrupt(hw::PIN_ENC_A), isrHandler, CHANGE);
    attachInterrupt(digitalPinToInterrupt(hw::PIN_ENC_B), isrHandler, CHANGE);
}

int32_t EncoderDriver::readDelta() {
    noInterrupts();
    int32_t raw = _rawSteps;
    interrupts();

    int32_t detents = raw / hw::ENC_STEPS_PER_DETENT;
    int32_t delta = detents - _consumedDetents;
    _consumedDetents = detents;
    return delta;
}

ButtonEvent EncoderDriver::pollButton() {
    uint32_t now = millis();
    bool rawPressed = (digitalRead(hw::PIN_ENC_SW) == LOW);

    if (rawPressed != _lastRawBtn) {
        _lastRawBtn = rawPressed;
        _lastDebounceMs = now;
    }

    if ((now - _lastDebounceMs) < 30) {
        return ButtonEvent::NONE;
    }

    if (rawPressed && !_btnDown) {
        _btnDown = true;
        _longFired = false;
        _btnDownMs = now;
    } else if (rawPressed && _btnDown && !_longFired && (now - _btnDownMs) >= 4000) {
        _longFired = true;
        return ButtonEvent::LONG_PRESS;
    } else if (!rawPressed && _btnDown) {
        _btnDown = false;
        if (!_longFired && (now - _btnDownMs) >= 35) {
            return ButtonEvent::SHORT_PRESS;
        }
    }

    return ButtonEvent::NONE;
}
