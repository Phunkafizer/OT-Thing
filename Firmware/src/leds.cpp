#include "leds.h"
#include "hwdef.h"

LedRgb ledRgb;

void LedDiscrete::init() {
    // Initialize discrete LED
}

void LedRgb::init() {
    rmtInit(GPIO_RMT_TX, RMT_TX_MODE, RMT_MEM_NUM_BLOCKS_1, RMT_FREQ_HZ);
    rmtSetEOT(GPIO_RMT_TX, 0); // idle level low

    pixels[0].r = 0;
    pixels[0].g = 0;
    pixels[0].b = 0;

    pixels[1].r = 0;
    pixels[1].g = 80;
    pixels[1].b = 0;

    pixels[2].r = 0;
    pixels[2].g = 0;
    pixels[2].b = 0;
}

void LedRgb::loop() {
    static uint32_t last_led = 0;

    if (millis() - last_led > 100) {
        last_led = millis();
        show();

        pixels[0].r += 10;
        pixels[1].g += 10;
    }
}

void LedRgb::show() {
    if (!rmtTransmitCompleted(GPIO_RMT_TX))
        return;

    for (int i = 0; i < NUM_LEDS; ++i) {
        // Farbe in ein 24-Bit-Format packen (hier GRB)
        uint32_t color = (pixels[i].r << 16) | (pixels[i].g << 8) | pixels[i].b;
        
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

void LedRgb::setTest(const bool value) {
    pixels[2].b = value ? 200 : 0;
    show();
}