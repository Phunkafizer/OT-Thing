#include "touch_driver.h"
#include "hw_config.h"
#include <Wire.h>

void TouchDriver::begin() {
    if (hw::PIN_TOUCH_RST >= 0) {
        pinMode(hw::PIN_TOUCH_RST, OUTPUT);
        digitalWrite(hw::PIN_TOUCH_RST, LOW);
        delay(10);
        digitalWrite(hw::PIN_TOUCH_RST, HIGH);
        delay(50);
    }
    if (hw::PIN_TOUCH_INT >= 0) {
        pinMode(hw::PIN_TOUCH_INT, INPUT_PULLUP);
    }

    Wire.begin(hw::PIN_TOUCH_SDA, hw::PIN_TOUCH_SCL, 400000);
}

bool TouchDriver::readRaw(int16_t &x, int16_t &y) {
    Wire.beginTransmission(hw::TOUCH_I2C_ADDR);
    Wire.write(0x02); // FingerNum + XH + XL + YH + YL (CST816D & FT3267 compatible)
    if (Wire.endTransmission(false) != 0) {
        return false;
    }

    if (Wire.requestFrom(hw::TOUCH_I2C_ADDR, (uint8_t)5) != 5) {
        return false;
    }

    uint8_t fingers = Wire.read() & 0x0F;
    uint8_t xh = Wire.read();
    uint8_t xl = Wire.read();
    uint8_t yh = Wire.read();
    uint8_t yl = Wire.read();

    if (fingers == 0 || fingers > 2) {
        return false;
    }

    x = ((int16_t)(xh & 0x0F) << 8) | xl;
    y = ((int16_t)(yh & 0x0F) << 8) | yl;
    return true;
}

TouchEvent TouchDriver::poll() {
    TouchEvent ev;
    uint32_t now = millis();
    if (now - _lastPollMs < 20) {
        return ev;
    }
    _lastPollMs = now;

    int16_t x = 0, y = 0;
    bool pressed = readRaw(x, y);

    if (pressed) {
        if (!_touching) {
            _touching = true;
            _startX = x;
            _startY = y;
            _startMs = now;
        }
        _lastX = x;
        _lastY = y;
    } else if (_touching) {
        _touching = false;
        int16_t dx = _lastX - _startX;
        int16_t dy = _lastY - _startY;
        int16_t adx = abs(dx);
        int16_t ady = abs(dy);

        constexpr int16_t SWIPE_THRESH = 38;
        if (adx >= SWIPE_THRESH && adx > ady) {
            ev.type = (dx < 0) ? TouchEventType::SWIPE_LEFT : TouchEventType::SWIPE_RIGHT;
            ev.x = _lastX;
            ev.y = _lastY;
        } else if (ady >= SWIPE_THRESH && ady > adx) {
            ev.type = (dy < 0) ? TouchEventType::SWIPE_UP : TouchEventType::SWIPE_DOWN;
            ev.x = _lastX;
            ev.y = _lastY;
        } else if ((now - _startMs) < 700) {
            ev.type = TouchEventType::TAP;
            ev.x = _lastX;
            ev.y = _lastY;
        }
    }

    return ev;
}
