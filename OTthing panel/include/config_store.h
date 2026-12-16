#pragma once

#include <Arduino.h>

struct AppConfig {
    String wifiSsid;
    String wifiPass;
    String otHost       = "otthing.local";
    uint16_t otPort     = 80;
    String otPassword;
    uint8_t activeCircuit = 0;      // 0 = HK1, 1 = HK2
    uint8_t brightness    = 220;    // 25..255
    uint8_t dimBrightness = 30;     // 0..255
    uint16_t dimTimeoutS  = 60;     // seconds, 0 = never dim
    uint8_t ledBrightness = 90;     // 0..255 (0 = off)
};

class ConfigStore {
public:
    void begin();
    void load(AppConfig &cfg);
    void save(const AppConfig &cfg);
    void saveActiveCircuit(uint8_t circuit);
    bool hasWifiCredentials(const AppConfig &cfg) const;
};

extern ConfigStore configStore;
