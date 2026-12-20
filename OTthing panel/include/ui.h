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
    FLOW_SETPOINT,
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
    static constexpr uint8_t METRIC_HISTORY_SAMPLES = 32;

    struct MetricHistory {
        char label[20] = {};
        float values[METRIC_HISTORY_SAMPLES] = {};
        uint8_t count = 0;
        uint8_t next = 0;
    };

    void flushPendingEdits(bool forceNow);
    void recordMetricHistory(const OTStatus &status);
    const MetricHistory *findMetricHistory(const char *label) const;
    void drawMetricHistory(const MetricHistory *history, uint32_t color);
    void nextScreen(int8_t dir);
    void cycleChMode();
    void cycleDhwMode();
    void toggleCircuit();
    void executeQuickAction(uint8_t idx);

    void drawSetupApScreen();
    void drawThermostatScreen(const OTStatus &st);
    void drawDhwScreen(const OTStatus &st);
    void drawFlowSetpointScreen(const OTStatus &st);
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
    MetricHistory _metricHistory[MAX_METRICS] = {};
    uint32_t _lastMetricHistoryUpdateMs = 0;

    // Debounced rotary setpoint editing
    bool _roomEditPending = false;
    bool _roomEditAwaitingStatus = false;
    float _roomEditValue = 21.0f;
    uint8_t _roomEditCircuit = 0;
    uint32_t _roomEditLastMs = 0;
    uint32_t _roomEditSentMs = 0;

    bool _dhwEditPending = false;
    bool _dhwEditAwaitingStatus = false;
    float _dhwEditValue = 50.0f;
    uint32_t _dhwEditLastMs = 0;
    uint32_t _dhwEditSentMs = 0;

    bool _flowEditPending = false;
    bool _flowEditAwaitingStatus = false;
    float _flowEditValue = 35.0f;
    uint8_t _flowEditCircuit = 0;
    uint32_t _flowEditLastMs = 0;
    uint32_t _flowEditSentMs = 0;

    // Toast feedback
    String _toastText;
    uint32_t _toastUntilMs = 0;

    uint32_t _lastFrameMs = 0;
};
