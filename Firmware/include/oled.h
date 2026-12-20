#pragma once

#include <Arduino.h>

class U8G2;

class OledDisplay {
public:
    bool begin();
    void loop();
    bool isPresent() const { return present; }

private:
    static constexpr uint32_t REFRESH_MS = 1000;
    static constexpr uint32_t PAGE_INTERVAL_MS = 5000;
    static constexpr uint8_t NUM_PAGES = 3;

    void drawBootSplash();
    void drawStatusBar();
    void drawConfigPage();
    void drawBoilerPage();
    void drawClimatePage();
    void drawSystemPage();
    void drawBadge(int16_t x, int16_t y, const char *text, bool active);
    void drawFlameIcon(int16_t x, int16_t y, bool active);
    void drawWifiIcon(int16_t x, int16_t y, bool connected, int32_t rssi);

    U8G2 *u8g2 {nullptr};
    bool present {false};
    uint8_t i2cAddr {0};
    uint8_t page {0};
    uint32_t lastRefreshMs {0};
    uint32_t lastPageSwitchMs {0};
};

extern OledDisplay oled;
