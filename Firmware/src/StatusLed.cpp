#include <Arduino.h>
#include "StatusLed.h"
#include "leds.h"

StatusLed statusLed;

void StatusLed::begin() {
    set(Pattern::LED_NORMAL);

    ticker.attach_ms(200, [this]() {
        leds->setStatusLed((pattern & mask) != 0);
        mask >>= 1;
        if (!mask)
            mask = 0x8000;
    });
}

void StatusLed::end() {
    ticker.detach();
    leds->setStatusLed(false);
}

void StatusLed::set(const Pattern pattern) {
    this->pattern = pattern;
    mask = 0x0001;
}