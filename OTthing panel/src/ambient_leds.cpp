#include "ambient_leds.h"
#include <math.h>

void AmbientLeds::begin() {
#if defined(TARGET_M5STACK_DIAL)
    pinMode(hw::PIN_BUZZER, OUTPUT);
    digitalWrite(hw::PIN_BUZZER, LOW);
#else
    rmtInit(hw::PIN_AMBIENT_LED, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, RMT_FREQ_HZ);
    rmtSetEOT(hw::PIN_AMBIENT_LED, 0);
    show(0, 0, 0);
#endif
}

void AmbientLeds::setBrightness(uint8_t brightness) {
    _brightness = brightness;
}

void AmbientLeds::tickClick() {
#if defined(TARGET_M5STACK_DIAL)
    if (_brightness > 0) {
        tone(hw::PIN_BUZZER, 2800, 12);
    }
#endif
}

void AmbientLeds::flashFeedback(uint8_t r, uint8_t g, uint8_t b, uint16_t durationMs) {
#if defined(TARGET_M5STACK_DIAL)
    (void)r; (void)g; (void)b; (void)durationMs;
    if (_brightness > 0) {
        tone(hw::PIN_BUZZER, 2200, 22);
    }
#else
    _fbR = r;
    _fbG = g;
    _fbB = b;
    _feedbackUntilMs = millis() + durationMs;
    _feedbackActive = true;
#endif
}

void AmbientLeds::update(AmbientState state) {
#if defined(TARGET_M5STACK_DIAL)
    (void)state;
    return;
#else
    uint32_t now = millis();
    if (now - _lastUpdateMs < 40) {
        return;
    }
    _lastUpdateMs = now;

    if (_brightness == 0 || state == AmbientState::OFF) {
        show(0, 0, 0);
        return;
    }

    uint8_t r = 0, g = 0, b = 0;
    float scale = (float)_brightness / 255.0f;

    if (_feedbackActive) {
        if ((int32_t)(now - _feedbackUntilMs) < 0) {
            r = (uint8_t)(_fbR * scale);
            g = (uint8_t)(_fbG * scale);
            b = (uint8_t)(_fbB * scale);
            show(r, g, b);
            return;
        }
        _feedbackActive = false;
    }

    float breath = 0.55f + 0.45f * sinf((float)now * 0.0025f);
    float fastPulse = 0.25f + 0.75f * (0.5f + 0.5f * sinf((float)now * 0.009f));

    switch (state) {
        case AmbientState::FLAME:
            r = (uint8_t)(255 * breath * scale);
            g = (uint8_t)(95 * breath * scale);
            b = (uint8_t)(10 * breath * scale);
            break;
        case AmbientState::DHW:
            r = (uint8_t)(255 * breath * scale);
            g = (uint8_t)(150 * breath * scale);
            b = (uint8_t)(40 * breath * scale);
            break;
        case AmbientState::COOLING:
            r = (uint8_t)(20 * breath * scale);
            g = (uint8_t)(170 * breath * scale);
            b = (uint8_t)(255 * breath * scale);
            break;
        case AmbientState::FAULT:
            r = (uint8_t)(255 * fastPulse * scale);
            g = 0;
            b = 0;
            break;
        case AmbientState::SETUP_AP:
            r = (uint8_t)(130 * breath * scale);
            g = (uint8_t)(40 * breath * scale);
            b = (uint8_t)(255 * breath * scale);
            break;
        case AmbientState::OFFLINE:
            r = (uint8_t)(120 * breath * scale);
            g = (uint8_t)(80 * breath * scale);
            b = 0;
            break;
        case AmbientState::IDLE:
        default:
            r = (uint8_t)(15 * scale);
            g = (uint8_t)(55 * scale);
            b = (uint8_t)(110 * scale);
            break;
    }

    show(r, g, b);
#endif
}

#if !defined(TARGET_M5STACK_DIAL)
void AmbientLeds::show(uint8_t r, uint8_t g, uint8_t b) {
    if (!rmtTransmitCompleted(hw::PIN_AMBIENT_LED)) {
        return;
    }

    constexpr uint16_t t1h = nsToTicks(800);
    constexpr uint16_t t1l = nsToTicks(450);
    constexpr uint16_t t0h = nsToTicks(400);
    constexpr uint16_t t0l = nsToTicks(850);

    for (int i = 0; i < hw::NUM_RGB_LEDS; ++i) {
        uint32_t grb = ((uint32_t)g << 16) | ((uint32_t)r << 8) | (uint32_t)b;
        for (int j = 0; j < 24; ++j) {
            rmt_data_t &d = _buf[i * 24 + j];
            if (grb & 0x800000) {
                d.level0 = 1; d.duration0 = t1h;
                d.level1 = 0; d.duration1 = t1l;
            } else {
                d.level0 = 1; d.duration0 = t0h;
                d.level1 = 0; d.duration1 = t0l;
            }
            grb <<= 1;
        }
    }

    rmtWriteAsync(hw::PIN_AMBIENT_LED, _buf, hw::NUM_RGB_LEDS * 24);
}
#endif
