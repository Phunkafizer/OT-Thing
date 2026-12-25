#pragma once
#include <Arduino.h>
#include "esp32-hal-rmt.h" // new RMT driver; legacy driver/rmt.h conflicts with the Arduino core (RGB_BUILTIN) and aborts at boot

class LedBase {
protected:
    bool hasSlave = false;
public:
    virtual void begin() = 0;
    virtual void loop() = 0;
    virtual void otMasterTx() = 0;
    virtual void otMasterRx() = 0;
    virtual void otSlaveTx() = 0;
    virtual void otSlaveRx() = 0;
    virtual void setStatusLed(const bool on) = 0;
    void setSlavePresent(const bool hasSlave);
};

class LedDiscrete: public LedBase {
private:
    void setLedOTRed(const bool on);
    void setLedOTGreen(const bool on);
    uint32_t lastRed = 0;
    uint32_t lastGreen = 0;
public:
    void begin() override;
    void loop() override;
    void otMasterTx() override;
    void otMasterRx() override;
    void otSlaveTx() override;
    void otSlaveRx() override;
    void setStatusLed(const bool on) override;
};

class LedRgb: public LedBase {
private:
    void show();
    static constexpr uint32_t OT_PULSE_MS = 50;
    static constexpr uint32_t RMT_FREQ_HZ = 40000000; // 1 tick = 25ns
    constexpr uint32_t ns_to_ticks(uint32_t ns) {
        return ns * (RMT_FREQ_HZ / 1000000) / 1000;
    }
    static constexpr uint8_t NUM_LEDS = 4;
    static constexpr uint32_t T0H = 500;
    static constexpr uint32_t T0L = 2000;
    static constexpr uint32_t T1H = 1200;
    static constexpr uint32_t T1L = 1300;
    enum LedIds: uint8_t {
        LED_STATUS = 3,
        LED_OT_MASTER = 2,
        LED_OT_SLAVE = 1,
        LED_X = 0
    };
    struct Pixel {
        uint32_t last = 0;
        uint8_t r;
        uint8_t g;
        uint8_t b;
        void set(const uint8_t red, const uint8_t green, const uint8_t blue) {
            r = red;
            g = green;
            b = blue;
        }
    } pixels[NUM_LEDS];
    rmt_data_t ledbuf[NUM_LEDS * 24];
public:
    void begin() override;
    void loop() override;
    void setStatusLed(const bool on) override;
    void otMasterTx() override;
    void otMasterRx() override;
    void otSlaveTx() override;
    void otSlaveRx() override;
};

extern LedBase *leds;
