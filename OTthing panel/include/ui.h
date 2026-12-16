#pragma once

#include <Arduino.h>
#include "display_driver.h"
#include "ot_client.h"
#include "config_store.h"
#include "touch_driver.h"
#include "encoder_driver.h"
#include "ambient_leds.h"

enum class ScreenId : uint8_t {
    THERMOSTAT = 0,
    DHW,
    BOILER,
    METRICS,
    ACTIONS,
    INFO,
    COUNT
};

class RemoteUI {
public:
    void begin(PanelDisplay *display, AppConfig *cfg, AmbientLeds *leds);
    void onEncoderDelta(int32_t delta);
    void onButtonEvent(ButtonEvent ev);
    void onTouchEvent(const TouchEvent &ev);
    void update(const OTStatus &status, bool apMode, bool wifiConnected, const String &ipStr);
    void showToast(const String &msg, uint16_t durationMs = 1800);

private:
    void flushPendingEdits(bool forceNow);
    void nextScreen(int8_t dir);
    void cycleChMode();
    void cycleDhwMode();
    void toggleCircuit();
    void executeQuickAction(uint8_t idx);

    void drawSetupApScreen();
    void drawThermostatScreen(const OTStatus &st);
    void drawDhwScreen(const OTStatus &st);
    void drawBoilerScreen(const OTStatus &st);
    void drawMetricsScreen(const OTStatus &st);
    void drawActionsScreen(const OTStatus &st);
    void drawInfoScreen(const OTStatus &st, bool wifiConnected, const String &ipStr);

    void drawPageDots();
    void drawToast();
    void drawFlameIcon(int16_t cx, int16_t cy, bool active);
    void drawDropIcon(int16_t cx, int16_t cy, uint32_t color);
    void drawModePill(const String &label, uint32_t bgColor, uint32_t fgColor);
    static uint32_t tempToColor(float temp, float minT, float maxT);
    static uint32_t modeToColor(const String &mode);
    static String nextClimateMode(const String &current);

    PanelDisplay *_display = nullptr;
    LGFX_Sprite *_canvas = nullptr;
    AppConfig *_cfg = nullptr;
    AmbientLeds *_leds = nullptr;

    ScreenId _screen = ScreenId::THERMOSTAT;
    OTStatus _lastStatus;
    uint8_t _selectedAction = 0;
    int16_t _selectedMetric = 0;

    // Debounced rotary setpoint editing
    bool _roomEditPending = false;
    float _roomEditValue = 21.0f;
    uint32_t _roomEditLastMs = 0;

    bool _dhwEditPending = false;
    float _dhwEditValue = 50.0f;
    uint32_t _dhwEditLastMs = 0;

    // Toast feedback
    String _toastText;
    uint32_t _toastUntilMs = 0;

    uint32_t _lastFrameMs = 0;
};
