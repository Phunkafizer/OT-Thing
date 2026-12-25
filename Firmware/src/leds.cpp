#include "leds.h"
#include "hwdef.h"

LedBase *leds;

void LedBase::setSlavePresent(const bool hasSlave) {
    this->hasSlave = hasSlave;
}

void LedDiscrete::begin() {
    pinMode(GPIO_OTRED_LED, OUTPUT);
    pinMode(GPIO_OTGREEN_LED, OUTPUT);
    pinMode(GPIO_STATUS_LED, OUTPUT);

    setLedOTGreen(false);
    setLedOTRed(false);
    setStatusLed(false);
}

void LedDiscrete::loop() {
    const uint32_t now = millis();
    if (uint32_t(now - lastGreen) > 100)
        setLedOTGreen(false);
    if (uint32_t(now - lastRed) > 100)
        setLedOTRed(false);
}

void LedDiscrete::setLedOTRed(const bool on) {
    digitalWrite(GPIO_OTRED_LED, !on);
}

void LedDiscrete::setLedOTGreen(const bool on) {
    digitalWrite(GPIO_OTGREEN_LED, on);
}

void LedDiscrete::otMasterTx() {
    if (!hasSlave) {
        setLedOTRed(true);
        lastRed = millis();
    }
}

void LedDiscrete::otMasterRx() {
    if (hasSlave) {
        setLedOTRed(true);
        lastRed = millis();
    }
    else {
        setLedOTGreen(true);
        lastGreen = millis();
    }
}

void LedDiscrete::otSlaveTx() {
}

void LedDiscrete::otSlaveRx() {
    setLedOTGreen(true);
    lastGreen = millis();
}

void LedDiscrete::setStatusLed(const bool on) {
    digitalWrite(GPIO_STATUS_LED, !on);
}


void LedRgb::begin() {
    rmtInit(GPIO_RMT_TX, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, RMT_FREQ_HZ);
    rmtSetEOT(GPIO_RMT_TX, 0); // idle level low

    for (int i=0; i<NUM_LEDS; i++)
        pixels[i].set(0, 0, 0);
    show();
}

void LedRgb::loop() {
    const uint32_t now = millis();
    // Only the OT pixels are pulsed; the status pixel keeps its state
    for (int i : {LED_OT_MASTER, LED_OT_SLAVE}) {
        if (uint32_t(now - pixels[i].last) > OT_PULSE_MS)
            pixels[i].set(0, 0, 0);
    }
    show();
}

void LedRgb::show() {
    if (!rmtTransmitCompleted(GPIO_RMT_TX))
        return;

    for (int i = 0; i < NUM_LEDS; ++i) {
        // Farbe in ein 24-Bit-Format packen (hier GRB)
        uint32_t color = (pixels[i].g << 16) | (pixels[i].r << 8) | pixels[i].b;
        
        for (int j = 0; j < 24; ++j) {
            bool is_high = (color & 0x800000) != 0;
            
            if (is_high) {
                // 1-Bit
                ledbuf[i * 24 + j].level0 = 1;
                ledbuf[i * 24 + j].duration0 = ns_to_ticks(T1H);
                ledbuf[i * 24 + j].level1 = 0;
                ledbuf[i * 24 + j].duration1 = ns_to_ticks(T1L);
            } else {
                // 0-Bit
                ledbuf[i * 24 + j].level0 = 1;
                ledbuf[i * 24 + j].duration0 = ns_to_ticks(T0H);
                ledbuf[i * 24 + j].level1 = 0;
                ledbuf[i * 24 + j].duration1 = ns_to_ticks(T0L);
            }
            
            color <<= 1;
        }
    }
    rmtWriteAsync(GPIO_RMT_TX, ledbuf, NUM_LEDS * 24);
}

void LedRgb::otMasterTx() {
    pixels[LED_OT_MASTER].set(200, 0, 0);
    pixels[LED_OT_MASTER].last = millis();
    show();
}

void LedRgb::otMasterRx() {
    pixels[LED_OT_MASTER].set(0, 200, 0);
    pixels[LED_OT_MASTER].last = millis();
    show();
}

void LedRgb::otSlaveTx() {
    pixels[LED_OT_SLAVE].set(200, 0, 0);
    pixels[LED_OT_SLAVE].last = millis();
    show();
}

void LedRgb::otSlaveRx() {
    pixels[LED_OT_SLAVE].set(0, 200, 0);
    pixels[LED_OT_SLAVE].last = millis();
    show();
}

void LedRgb::setStatusLed(const bool on) {
    pixels[LED_STATUS].set(0, on ? 200 : 0, 0);
    show();
}
