#include "ui.h"
#include <math.h>
#include <WiFi.h>
#include "web_setup.h"

static constexpr uint32_t COL_BG          = 0x0B0F17;
static constexpr uint32_t COL_CARD        = 0x161F2D;
static constexpr uint32_t COL_TRACK       = 0x1E293B;
static constexpr uint32_t COL_TEXT        = 0xF1F5F9;
static constexpr uint32_t COL_MUTED       = 0x8A9BB0;
static constexpr uint32_t COL_ACCENT      = 0xFF7A1A;
static constexpr uint32_t COL_AMBER       = 0xFFB020;
static constexpr uint32_t COL_CYAN        = 0x22C7E5;
static constexpr uint32_t COL_GREEN       = 0x34D399;
static constexpr uint32_t COL_RED         = 0xF43F5E;
static constexpr uint32_t COL_PURPLE      = 0xA855F7;

static constexpr uint32_t SETPOINT_DEBOUNCE_MS = 450;
static constexpr uint32_t SETPOINT_CONFIRM_TIMEOUT_MS = 10000;

static uint32_t blendColor(const uint32_t foreground, const uint32_t background, const uint8_t amount) {
    uint32_t r = ((((foreground >> 16) & 0xFF) * amount) + (((background >> 16) & 0xFF) * (100 - amount))) / 100;
    uint32_t g = ((((foreground >> 8) & 0xFF) * amount) + (((background >> 8) & 0xFF) * (100 - amount))) / 100;
    uint32_t b = (((foreground & 0xFF) * amount) + ((background & 0xFF) * (100 - amount))) / 100;
    return (r << 16) | (g << 8) | b;
}

void RemoteUI::begin(PanelDisplay *display, AppConfig *cfg, AmbientLeds *leds) {
    _display = display;
    _cfg = cfg;
    _leds = leds;

    _canvas = new LGFX_Sprite(_display);
    if (hw::HAS_PSRAM) {
        _canvas->setPsram(true);
        _canvas->setColorDepth(16);
        if (!_canvas->createSprite(hw::LCD_WIDTH, hw::LCD_HEIGHT)) {
            _canvas->setPsram(false);
            _canvas->setColorDepth(8);
            _canvas->createSprite(hw::LCD_WIDTH, hw::LCD_HEIGHT);
        }
    } else {
        // 8-bit RGB332 sprite uses only 57.6 KB SRAM on targets without PSRAM (e.g. M5Stack Dial)
        _canvas->setPsram(false);
        _canvas->setColorDepth(8);
        _canvas->createSprite(hw::LCD_WIDTH, hw::LCD_HEIGHT);
    }
    _canvas->setTextWrap(false);
}

void RemoteUI::showToast(const String &msg, uint16_t durationMs) {
    _toastText = msg;
    _toastUntilMs = millis() + durationMs;
}

void RemoteUI::nextScreen(int8_t dir) {
    flushPendingEdits(true);
    int count = (int)ScreenId::COUNT;
    int cur = (int)_screen;
    cur = (cur + dir + count) % count;
    _screen = (ScreenId)cur;
}

String RemoteUI::nextClimateMode(const String &current) {
    if (current == "auto") return "heat";
    if (current == "heat") return "off";
    return "auto";
}

void RemoteUI::cycleChMode() {
    uint8_t ch = _cfg->activeCircuit;
    String cur = _lastStatus.hc[ch].ctrlMode;
    String next = nextClimateMode(cur);
    const char *key = (ch == 0) ? "chMode1" : "chMode2";
    otClient.queueSet(key, next);
    String label = next;
    label.toUpperCase();
    showToast("HC" + String(ch + 1) + " -> " + label);
    if (_leds) _leds->flashFeedback(255, 140, 30, 450);
}

void RemoteUI::cycleDhwMode() {
    String cur = _lastStatus.dhw.ctrlMode;
    String next = nextClimateMode(cur);
    otClient.queueSet("dhwMode", next);
    String label = next;
    label.toUpperCase();
    showToast("DHW -> " + label);
    if (_leds) _leds->flashFeedback(34, 199, 229, 450);
}

void RemoteUI::toggleCircuit() {
    flushPendingEdits(true);
    _cfg->activeCircuit = (_cfg->activeCircuit == 0) ? 1 : 0;
    configStore.saveActiveCircuit(_cfg->activeCircuit);
    showToast("Circuit HC" + String(_cfg->activeCircuit + 1));
    if (_leds) _leds->flashFeedback(80, 180, 255, 400);
}

void RemoteUI::executeQuickAction(uint8_t idx) {
    uint8_t ch = _cfg->activeCircuit;
    switch (idx) {
        case 0: {
            bool active = (_lastStatus.hc[ch].turboDuration > 0);
            const char *kShift = (ch == 0) ? "turboShift1" : "turboShift2";
            const char *kDur   = (ch == 0) ? "turboDuration1" : "turboDuration2";
            if (active) {
                otClient.queueSet(kDur, "0");
                showToast("Turbo OFF");
                if (_leds) _leds->flashFeedback(60, 140, 220, 500);
            } else {
                otClient.queueSet(kShift, "5.0");
                otClient.queueSet(kDur, "30");
                showToast("Turbo +5C 30m");
                if (_leds) _leds->flashFeedback(255, 80, 10, 650);
            }
            break;
        }
        case 1:
            toggleCircuit();
            break;
        case 2: {
            bool nextSummer = !_lastStatus.boiler.summerMode;
            otClient.queueSet("summerMode", nextSummer ? "ON" : "OFF");
            showToast(nextSummer ? "Summer ON" : "Summer OFF");
            if (_leds) _leds->flashFeedback(255, 190, 40, 500);
            break;
        }
        case 3:
            cycleChMode();
            break;
        default:
            break;
    }
}

void RemoteUI::onEncoderDelta(int32_t delta) {
    if (delta == 0) return;

    switch (_screen) {
        case ScreenId::THERMOSTAT: {
            uint8_t ch = _cfg->activeCircuit;
            if (_roomEditCircuit != ch && (_roomEditPending || _roomEditAwaitingStatus)) {
                if (_roomEditPending) {
                    flushPendingEdits(true);
                }
                _roomEditAwaitingStatus = false;
            }
            if (!_roomEditPending && !_roomEditAwaitingStatus) {
                _roomEditCircuit = ch;
                _roomEditValue = _lastStatus.hc[ch].roomSetpoint;
                if (isnan(_roomEditValue) || _roomEditValue < 5.0f || _roomEditValue > 30.0f) {
                    _roomEditValue = 21.0f;
                }
            }
            _roomEditValue = roundf((_roomEditValue + delta * 0.5f) * 2.0f) / 2.0f;
            _roomEditValue = constrain(_roomEditValue, 5.0f, 30.0f);
            _roomEditPending = true;
            _roomEditLastMs = millis();

            if (_leds) {
                uint32_t c = tempToColor(_roomEditValue, 15.0f, 26.0f);
                _leds->flashFeedback((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, 400);
            }
            break;
        }
        case ScreenId::DHW: {
            if (!_dhwEditPending && !_dhwEditAwaitingStatus) {
                _dhwEditValue = _lastStatus.dhw.setpoint;
                if (isnan(_dhwEditValue) || _dhwEditValue < 30.0f || _dhwEditValue > 65.0f) {
                    _dhwEditValue = 50.0f;
                }
            }
            _dhwEditValue = roundf(_dhwEditValue + (float)delta);
            _dhwEditValue = constrain(_dhwEditValue, 30.0f, 65.0f);
            _dhwEditPending = true;
            _dhwEditLastMs = millis();

            if (_leds) {
                uint32_t c = tempToColor(_dhwEditValue, 35.0f, 60.0f);
                _leds->flashFeedback((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, 400);
            }
            break;
        }
        case ScreenId::FLOW_SETPOINT: {
            uint8_t ch = _cfg->activeCircuit;
            const HeaterCircuitStatus &hc = _lastStatus.hc[ch];
            if (hc.ctrlMode != "heat") {
                showToast("Set mode to HEAT first");
                break;
            }
            if (!hc.valid || !isfinite(hc.flowSetpoint)) {
                showToast("No flow setpoint available");
                break;
            }
            if (_flowEditCircuit != ch && (_flowEditPending || _flowEditAwaitingStatus)) {
                if (_flowEditPending) {
                    flushPendingEdits(true);
                }
                _flowEditAwaitingStatus = false;
            }
            if (!_flowEditPending && !_flowEditAwaitingStatus) {
                _flowEditCircuit = ch;
                _flowEditValue = hc.flowSetpoint;
            }
            _flowEditValue = roundf((_flowEditValue + delta * 0.5f) * 2.0f) / 2.0f;
            _flowEditValue = max(20.0f, _flowEditValue);
            _flowEditPending = true;
            _flowEditLastMs = millis();

            if (_leds) {
                uint32_t c = tempToColor(_flowEditValue, 30.0f, 65.0f);
                _leds->flashFeedback((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, 400);
            }
            break;
        }
        case ScreenId::METRICS: {
            int count = (int)_lastStatus.metricCount;
            if (count > 0) {
                _selectedMetric = (_selectedMetric + (delta > 0 ? 1 : -1) + count) % count;
            }
            break;
        }
        case ScreenId::ACTIONS: {
            int next = ((int)_selectedAction + (delta > 0 ? 1 : -1) + 4) % 4;
            _selectedAction = (uint8_t)next;
            break;
        }
        case ScreenId::BOILER:
        case ScreenId::INFO:
        default:
            nextScreen(delta > 0 ? 1 : -1);
            break;
    }
}

void RemoteUI::onButtonEvent(ButtonEvent ev) {
    if (ev != ButtonEvent::SHORT_PRESS) {
        return;
    }

    switch (_screen) {
        case ScreenId::THERMOSTAT:
        case ScreenId::FLOW_SETPOINT:
            cycleChMode();
            break;
        case ScreenId::DHW:
            cycleDhwMode();
            break;
        case ScreenId::ACTIONS:
            executeQuickAction(_selectedAction);
            break;
        default:
            nextScreen(1);
            break;
    }
}

void RemoteUI::onTouchEvent(const TouchEvent &ev) {
    if (ev.type == TouchEventType::SWIPE_LEFT) {
        nextScreen(1);
    } else if (ev.type == TouchEventType::SWIPE_RIGHT) {
        nextScreen(-1);
    }
}

void RemoteUI::flushPendingEdits(bool forceNow) {
    uint32_t now = millis();
    if (_roomEditPending && (forceNow || (now - _roomEditLastMs) >= SETPOINT_DEBOUNCE_MS)) {
        const char *key = (_roomEditCircuit == 0) ? "roomSetpoint1" : "roomSetpoint2";
        char buf[12];
        snprintf(buf, sizeof(buf), "%.1f", _roomEditValue);
        if (otClient.queueSet(key, String(buf))) {
            _roomEditPending = false;
            _roomEditAwaitingStatus = true;
            _roomEditSentMs = now;
            showToast("HC" + String(_roomEditCircuit + 1) + " Set " + String(buf) + " C");
        } else {
            _roomEditPending = false;
            _roomEditAwaitingStatus = false;
            showToast("HC" + String(_roomEditCircuit + 1) + " Set failed");
        }
    }

    if (_dhwEditPending && (forceNow || (now - _dhwEditLastMs) >= SETPOINT_DEBOUNCE_MS)) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%.1f", _dhwEditValue);
        if (otClient.queueSet("dhwSetTemp", String(buf))) {
            _dhwEditPending = false;
            _dhwEditAwaitingStatus = true;
            _dhwEditSentMs = now;
            showToast("DHW Set " + String((int)roundf(_dhwEditValue)) + " C");
        } else {
            _dhwEditPending = false;
            _dhwEditAwaitingStatus = false;
            showToast("DHW Set failed");
        }
    }

    if (_flowEditPending && (forceNow || (now - _flowEditLastMs) >= SETPOINT_DEBOUNCE_MS)) {
        const char *key = (_flowEditCircuit == 0) ? "chSetTemp1" : "chSetTemp2";
        char buf[12];
        snprintf(buf, sizeof(buf), "%.1f", _flowEditValue);
        if (otClient.queueSet(key, String(buf))) {
            _flowEditPending = false;
            _flowEditAwaitingStatus = true;
            _flowEditSentMs = now;
            showToast("HC" + String(_flowEditCircuit + 1) + " Flow " + String(buf) + " C");
        } else {
            _flowEditPending = false;
            _flowEditAwaitingStatus = false;
            showToast("HC" + String(_flowEditCircuit + 1) + " Flow set failed");
        }
    }
}

void RemoteUI::recordMetricHistory(const OTStatus &status) {
    if (!status.online || status.lastUpdateMs == 0 || status.lastUpdateMs == _lastMetricHistoryUpdateMs) {
        return;
    }
    _lastMetricHistoryUpdateMs = status.lastUpdateMs;

    for (uint8_t i = 0; i < status.metricCount; ++i) {
        const MetricItem &metric = status.metrics[i];
        char *end = nullptr;
        float value = strtof(metric.value, &end);
        if (end == metric.value || !isfinite(value)) {
            continue;
        }

        MetricHistory *history = nullptr;
        for (MetricHistory &entry : _metricHistory) {
            if (entry.label[0] != '\0' && strcmp(entry.label, metric.label) == 0) {
                history = &entry;
                break;
            }
        }
        if (!history) {
            for (MetricHistory &entry : _metricHistory) {
                if (entry.label[0] == '\0') {
                    history = &entry;
                    strlcpy(entry.label, metric.label, sizeof(entry.label));
                    break;
                }
            }
        }
        if (!history) {
            continue;
        }

        history->values[history->next] = value;
        history->next = (history->next + 1) % METRIC_HISTORY_SAMPLES;
        if (history->count < METRIC_HISTORY_SAMPLES) {
            ++history->count;
        }
    }
}

const RemoteUI::MetricHistory *RemoteUI::findMetricHistory(const char *label) const {
    for (const MetricHistory &entry : _metricHistory) {
        if (entry.label[0] != '\0' && strcmp(entry.label, label) == 0) {
            return &entry;
        }
    }
    return nullptr;
}

void RemoteUI::drawMetricHistory(const MetricHistory *history, const uint32_t color) {
    if (!history || history->count < 2) {
        return;
    }

    const uint8_t oldest = (history->next + METRIC_HISTORY_SAMPLES - history->count) % METRIC_HISTORY_SAMPLES;
    float minValue = history->values[oldest];
    float maxValue = minValue;
    for (uint8_t i = 1; i < history->count; ++i) {
        float value = history->values[(oldest + i) % METRIC_HISTORY_SAMPLES];
        minValue = min(minValue, value);
        maxValue = max(maxValue, value);
    }

    if (fabsf(maxValue - minValue) < 0.6f) {
        float center = (maxValue + minValue) / 2.0f;
        minValue = center - 0.3f;
        maxValue = center + 0.3f;
    } else {
        float padding = (maxValue - minValue) * 0.12f;
        minValue -= padding;
        maxValue += padding;
    }

    constexpr int16_t left = 30;
    constexpr int16_t right = 210;
    constexpr int16_t top = 117;
    constexpr int16_t bottom = 145;
    const uint32_t areaColor = blendColor(color, COL_CARD, 14);
    const uint32_t lineColor = blendColor(color, COL_CARD, 65);

    auto pointFor = [&](const uint8_t index, int16_t &x, int16_t &y) {
        const float value = history->values[(oldest + index) % METRIC_HISTORY_SAMPLES];
        const float normalized = (value - minValue) / (maxValue - minValue);
        x = left + (int16_t)((right - left) * index / (history->count - 1));
        y = bottom - (int16_t)roundf(normalized * (bottom - top));
    };

    int16_t prevX, prevY;
    pointFor(0, prevX, prevY);
    for (uint8_t i = 1; i < history->count; ++i) {
        int16_t x, y;
        pointFor(i, x, y);
        _canvas->fillTriangle(prevX, prevY, x, y, x, bottom, areaColor);
        _canvas->fillTriangle(prevX, prevY, prevX, bottom, x, bottom, areaColor);
        _canvas->drawLine(prevX, prevY, x, y, lineColor);
        prevX = x;
        prevY = y;
    }
}

uint32_t RemoteUI::tempToColor(float temp, float minT, float maxT) {
    float t = constrain((temp - minT) / (maxT - minT), 0.0f, 1.0f);
    uint8_t r, g, b;
    if (t < 0.35f) {
        float k = t / 0.35f;
        r = (uint8_t)(30 + 20 * k);
        g = (uint8_t)(160 + 60 * k);
        b = (uint8_t)(245 - 55 * k);
    } else if (t < 0.7f) {
        float k = (t - 0.35f) / 0.35f;
        r = (uint8_t)(50 + 205 * k);
        g = (uint8_t)(220 - 55 * k);
        b = (uint8_t)(190 - 160 * k);
    } else {
        float k = (t - 0.7f) / 0.3f;
        r = 255;
        g = (uint8_t)(165 - 115 * k);
        b = (uint8_t)(30 - 10 * k);
    }
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | b;
}

uint32_t RemoteUI::modeToColor(const String &mode) {
    if (mode == "heat") return COL_ACCENT;
    if (mode == "auto") return COL_GREEN;
    return 0x475569;
}

void RemoteUI::drawFlameIcon(int16_t cx, int16_t cy, bool active) {
    uint32_t outer = active ? COL_ACCENT : 0x334155;
    uint32_t inner = active ? 0xFFE066 : 0x1E293B;
    _canvas->fillCircle(cx, cy + 3, 6, outer);
    _canvas->fillTriangle(cx - 6, cy + 2, cx + 6, cy + 2, cx, cy - 8, outer);
    _canvas->fillCircle(cx, cy + 4, 3, inner);
    _canvas->fillTriangle(cx - 3, cy + 3, cx + 3, cy + 3, cx, cy - 2, inner);
}

void RemoteUI::drawDropIcon(int16_t cx, int16_t cy, uint32_t color) {
    _canvas->fillCircle(cx, cy + 3, 6, color);
    _canvas->fillTriangle(cx - 6, cy + 2, cx + 6, cy + 2, cx, cy - 8, color);
    _canvas->fillCircle(cx - 2, cy + 2, 1, 0xFFFFFF);
}

void RemoteUI::drawModePill(const String &label, uint32_t bgColor, uint32_t fgColor) {
    int16_t w = 88;
    int16_t h = 26;
    int16_t x = 120 - w / 2;
    int16_t y = 183;
    _canvas->fillRoundRect(x, y, w, h, 13, bgColor);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(fgColor);
    _canvas->drawString(label, 120, y + h / 2);
}

void RemoteUI::drawPageDots() {
    const int count = (int)ScreenId::COUNT;
    const int spacing = 12;
    const int startX = 120 - ((count - 1) * spacing) / 2;
    const int y = 222;
    for (int i = 0; i < count; ++i) {
        bool active = (i == (int)_screen);
        _canvas->fillCircle(startX + i * spacing, y, active ? 3 : 2, active ? COL_TEXT : 0x3A475C);
    }
}

void RemoteUI::drawToast() {
    if (_toastText.isEmpty() || (int32_t)(millis() - _toastUntilMs) >= 0) {
        return;
    }
    _canvas->fillRoundRect(34, 22, 172, 26, 13, 0x1E293B);
    _canvas->drawRoundRect(34, 22, 172, 26, 13, COL_ACCENT);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(COL_TEXT);
    _canvas->drawString(_toastText, 120, 35);
}

void RemoteUI::drawSetupApScreen() {
    _canvas->fillArc(120, 120, 118, 110, 0, 360, COL_PURPLE);
    _canvas->setTextDatum(middle_center);

    _canvas->setFont(&fonts::FreeSansBold12pt7b);
    _canvas->setTextColor(COL_PURPLE);
    _canvas->drawString("WIFI SETUP", 120, 62);

    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("Connect to WiFi:", 120, 96);

    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextColor(COL_TEXT);
    _canvas->drawString(WebSetup::AP_SSID, 120, 120);

    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("Open in browser:", 120, 152);

    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextColor(COL_CYAN);
    _canvas->drawString("http://192.168.4.1", 120, 176);
}

void RemoteUI::drawThermostatScreen(const OTStatus &st) {
    uint8_t ch = _cfg->activeCircuit;
    const HeaterCircuitStatus &hc = st.hc[ch];

    bool showLocalSetpoint = _roomEditCircuit == ch && (_roomEditPending || _roomEditAwaitingStatus);
    float setpoint = showLocalSetpoint ? _roomEditValue : hc.roomSetpoint;
    if (isnan(setpoint)) setpoint = 21.0f;

    constexpr float MIN_T = 10.0f;
    constexpr float MAX_T = 28.0f;
    constexpr float START_ANG = 135.0f;
    constexpr float SWEEP_ANG = 270.0f;

    // Background gauge track
    _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG, COL_TRACK);

    // Filled temperature arc
    float norm = constrain((setpoint - MIN_T) / (MAX_T - MIN_T), 0.0f, 1.0f);
    uint32_t arcColor = tempToColor(setpoint, 15.0f, 26.0f);
    if (norm > 0.01f) {
        _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG * norm, arcColor);
    }

    // Current room temperature tick on the arc
    if (!isnan(hc.roomTemp)) {
        float curNorm = constrain((hc.roomTemp - MIN_T) / (MAX_T - MIN_T), 0.0f, 1.0f);
        float rad = (START_ANG + SWEEP_ANG * curNorm) * DEG_TO_RAD;
        int16_t tx = 120 + (int16_t)roundf(cosf(rad) * 109.0f);
        int16_t ty = 120 + (int16_t)roundf(sinf(rad) * 109.0f);
        _canvas->fillCircle(tx, ty, 5, COL_BG);
        _canvas->fillCircle(tx, ty, 3, COL_TEXT);
    }

    // Setpoint knob indicator dot
    {
        float rad = (START_ANG + SWEEP_ANG * norm) * DEG_TO_RAD;
        int16_t kx = 120 + (int16_t)roundf(cosf(rad) * 109.0f);
        int16_t ky = 120 + (int16_t)roundf(sinf(rad) * 109.0f);
        _canvas->fillCircle(kx, ky, showLocalSetpoint ? 8 : 6, COL_TEXT);
        _canvas->fillCircle(kx, ky, 3, arcColor);
    }

    // Top badge: Circuit + Flame + Online status
    _canvas->fillRoundRect(82, 36, 76, 22, 11, COL_CARD);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(COL_TEXT);
    String hcBadge = "HC" + String(ch + 1);
    if (hc.turboDuration > 0) hcBadge += " T";
    _canvas->drawString(hcBadge, 112, 47);

    // Online dot inside badge
    _canvas->fillCircle(146, 47, 4, st.online ? COL_GREEN : COL_RED);

    // Flame & fault indicators flanking the top
    drawFlameIcon(65, 62, st.boiler.flame);
    if (st.boiler.fault) {
        _canvas->fillCircle(175, 62, 7, COL_RED);
        _canvas->setFont(&fonts::FreeSansBold9pt7b);
        _canvas->setTextColor(COL_TEXT);
        _canvas->drawString("!", 175, 62);
    } else if (st.boiler.summerMode) {
        _canvas->fillCircle(175, 62, 6, COL_AMBER);
    }

    // Big central setpoint temperature
    char spBuf[16];
    snprintf(spBuf, sizeof(spBuf), "%.1f", setpoint);
    _canvas->setFont(&fonts::FreeSansBold24pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(showLocalSetpoint ? arcColor : COL_TEXT);
    _canvas->drawString(spBuf, 114, 112);

    _canvas->setFont(&fonts::FreeSansBold12pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("C", 168, 104);
    _canvas->drawCircle(159, 96, 3, COL_MUTED);

    // Sub-readout: Room actual & Outside temp
    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextDatum(middle_center);
    char infoBuf[40];
    if (!isnan(hc.roomTemp) && !isnan(st.boiler.outsideTemp)) {
        snprintf(infoBuf, sizeof(infoBuf), "Act %.1f  |  Out %.1f", hc.roomTemp, st.boiler.outsideTemp);
    } else if (!isnan(hc.roomTemp)) {
        snprintf(infoBuf, sizeof(infoBuf), "Room %.1f C", hc.roomTemp);
    } else if (!st.online) {
        snprintf(infoBuf, sizeof(infoBuf), "%s", st.authFailed ? "Auth Error" : "OTThing offline");
    } else if (!isnan(st.boiler.outsideTemp)) {
        snprintf(infoBuf, sizeof(infoBuf), "Out %.1f C", st.boiler.outsideTemp);
    } else {
        snprintf(infoBuf, sizeof(infoBuf), "No temp data");
    }
    _canvas->setTextColor(st.online ? COL_MUTED : COL_RED);
    _canvas->drawString(infoBuf, 120, 152);

    // Mode pill at bottom
    String modeLabel = hc.ctrlMode;
    modeLabel.toUpperCase();
    if (hc.suspended && hc.ctrlMode != "off") {
        modeLabel = "PAUSED";
    }
    drawModePill(modeLabel, modeToColor(hc.ctrlMode), COL_BG);
}

void RemoteUI::drawDhwScreen(const OTStatus &st) {
    bool showLocalSetpoint = _dhwEditPending || _dhwEditAwaitingStatus;
    float setpoint = showLocalSetpoint ? _dhwEditValue : st.dhw.setpoint;
    if (isnan(setpoint)) setpoint = 50.0f;

    constexpr float MIN_T = 30.0f;
    constexpr float MAX_T = 65.0f;
    constexpr float START_ANG = 135.0f;
    constexpr float SWEEP_ANG = 270.0f;

    _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG, COL_TRACK);

    float norm = constrain((setpoint - MIN_T) / (MAX_T - MIN_T), 0.0f, 1.0f);
    uint32_t arcColor = st.boiler.dhwMode ? COL_AMBER : COL_CYAN;
    if (norm > 0.01f) {
        _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG * norm, arcColor);
    }

    float rad = (START_ANG + SWEEP_ANG * norm) * DEG_TO_RAD;
    int16_t kx = 120 + (int16_t)roundf(cosf(rad) * 109.0f);
    int16_t ky = 120 + (int16_t)roundf(sinf(rad) * 109.0f);
    _canvas->fillCircle(kx, ky, showLocalSetpoint ? 8 : 6, COL_TEXT);
    _canvas->fillCircle(kx, ky, 3, arcColor);

    // Header
    drawDropIcon(78, 48, arcColor);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_left);
    _canvas->setTextColor(COL_TEXT);
    _canvas->drawString("HOT WATER", 92, 49);

    // Big setpoint
    char spBuf[12];
    snprintf(spBuf, sizeof(spBuf), "%d", (int)roundf(setpoint));
    _canvas->setFont(&fonts::FreeSansBold24pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(showLocalSetpoint ? arcColor : COL_TEXT);
    _canvas->drawString(spBuf, 112, 112);

    _canvas->setFont(&fonts::FreeSansBold12pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("C", 156, 104);
    _canvas->drawCircle(147, 96, 3, COL_MUTED);

    // Current DHW temp
    char curBuf[32];
    if (!isnan(st.dhw.currentTemp)) {
        snprintf(curBuf, sizeof(curBuf), "Tank Actual %.1f C", st.dhw.currentTemp);
    } else {
        snprintf(curBuf, sizeof(curBuf), "Tank Actual --.- C");
    }
    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString(curBuf, 120, 152);

    String modeLabel = st.dhw.ctrlMode;
    modeLabel.toUpperCase();
    drawModePill(modeLabel, modeToColor(st.dhw.ctrlMode), COL_BG);
}

void RemoteUI::drawFlowSetpointScreen(const OTStatus &st) {
    uint8_t ch = _cfg->activeCircuit;
    const HeaterCircuitStatus &hc = st.hc[ch];
    bool showLocalSetpoint = _flowEditCircuit == ch && (_flowEditPending || _flowEditAwaitingStatus);
    float flowSetpoint = showLocalSetpoint ? _flowEditValue : hc.flowSetpoint;
    bool hasSetpoint = isfinite(flowSetpoint);
    bool flowOff = hasSetpoint && flowSetpoint <= 0.0f;

    constexpr float MIN_T = 20.0f;
    constexpr float MAX_T = 90.0f;
    constexpr float START_ANG = 135.0f;
    constexpr float SWEEP_ANG = 270.0f;

    _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG, COL_TRACK);

    float setpoint = hasSetpoint ? constrain(flowSetpoint, MIN_T, MAX_T) : MIN_T;
    float norm = constrain((setpoint - MIN_T) / (MAX_T - MIN_T), 0.0f, 1.0f);
    uint32_t arcColor = hasSetpoint && !flowOff ? tempToColor(setpoint, MIN_T, MAX_T) : COL_MUTED;
    if (hasSetpoint && !flowOff && norm > 0.01f) {
        _canvas->fillArc(120, 120, 116, 102, START_ANG, START_ANG + SWEEP_ANG * norm, arcColor);
    }

    if (isfinite(st.boiler.flowTemp)) {
        float actualNorm = constrain((st.boiler.flowTemp - MIN_T) / (MAX_T - MIN_T), 0.0f, 1.0f);
        float actualRad = (START_ANG + SWEEP_ANG * actualNorm) * DEG_TO_RAD;
        int16_t tx = 120 + (int16_t)roundf(cosf(actualRad) * 109.0f);
        int16_t ty = 120 + (int16_t)roundf(sinf(actualRad) * 109.0f);
        _canvas->fillCircle(tx, ty, 5, COL_BG);
        _canvas->fillCircle(tx, ty, 3, COL_TEXT);
    }

    _canvas->setFont(&fonts::Font2);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("FLOW SETPOINT", 120, 29);

    _canvas->fillRoundRect(82, 37, 76, 22, 11, COL_CARD);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(COL_TEXT);
    _canvas->drawString("HC" + String(ch + 1), 112, 48);
    _canvas->fillCircle(146, 48, 4, st.online ? COL_GREEN : COL_RED);

    drawFlameIcon(65, 62, st.boiler.flame);
    if (st.boiler.fault) {
        _canvas->fillCircle(175, 62, 7, COL_RED);
        _canvas->setFont(&fonts::FreeSansBold9pt7b);
        _canvas->setTextColor(COL_TEXT);
        _canvas->drawString("!", 175, 62);
    }

    char setpointBuf[16];
    if (!hasSetpoint) {
        snprintf(setpointBuf, sizeof(setpointBuf), "--.-");
    } else if (flowOff) {
        snprintf(setpointBuf, sizeof(setpointBuf), "OFF");
    } else {
        snprintf(setpointBuf, sizeof(setpointBuf), "%.1f", flowSetpoint);
    }
    _canvas->setFont(&fonts::FreeSansBold24pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(showLocalSetpoint ? arcColor : (hasSetpoint && !flowOff ? arcColor : COL_MUTED));
    _canvas->drawString(setpointBuf, 114, 112);

    if (hasSetpoint && !flowOff) {
        _canvas->setFont(&fonts::FreeSansBold12pt7b);
        _canvas->setTextColor(COL_MUTED);
        _canvas->drawString("C", 168, 104);
        _canvas->drawCircle(159, 96, 3, COL_MUTED);
    }

    char actualBuf[32];
    if (isfinite(st.boiler.flowTemp)) {
        snprintf(actualBuf, sizeof(actualBuf), "Actual %.1f C", st.boiler.flowTemp);
    } else {
        snprintf(actualBuf, sizeof(actualBuf), "Actual --.- C");
    }
    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(st.online ? COL_MUTED : COL_RED);
    _canvas->drawString(actualBuf, 120, 152);

    String modeLabel = hc.ctrlMode;
    modeLabel.toUpperCase();
    if (hc.suspended && hc.ctrlMode != "off") {
        modeLabel = "PAUSED";
    }
    drawModePill(modeLabel, modeToColor(hc.ctrlMode), COL_BG);
}

void RemoteUI::drawBoilerScreen(const OTStatus &st) {
    // Outer modulation ring
    _canvas->fillArc(120, 120, 118, 110, 0, 360, COL_TRACK);
    float mod = constrain(st.boiler.modulation, 0.0f, 100.0f);
    if (mod > 0.5f) {
        uint32_t modCol = st.boiler.flame ? COL_ACCENT : COL_CYAN;
        _canvas->fillArc(120, 120, 118, 110, 270.0f, 270.0f + 3.6f * mod, modCol);
    }

    _canvas->setTextDatum(middle_center);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("BOILER STATUS", 120, 34);

    // 2x2 telemetry tiles
    auto drawTile = [&](int16_t x, int16_t y, const char *label, const String &val, uint32_t valCol) {
        _canvas->fillRoundRect(x, y, 86, 54, 10, COL_CARD);
        _canvas->setFont(&fonts::Font2);
        _canvas->setTextDatum(top_center);
        _canvas->setTextColor(COL_MUTED);
        _canvas->drawString(label, x + 43, y + 6);

        _canvas->setFont(&fonts::FreeSansBold9pt7b);
        _canvas->setTextDatum(bottom_center);
        _canvas->setTextColor(valCol);
        _canvas->drawString(val, x + 43, y + 48);
    };

    char b1[16], b2[16], b3[16], b4[16];
    if (!isnan(st.boiler.flowTemp))   snprintf(b1, sizeof(b1), "%.1f C", st.boiler.flowTemp);   else strcpy(b1, "--.-");
    if (!isnan(st.boiler.returnTemp)) snprintf(b2, sizeof(b2), "%.1f C", st.boiler.returnTemp); else strcpy(b2, "--.-");
    if (!isnan(st.boiler.pressure))   snprintf(b3, sizeof(b3), "%.2f bar", st.boiler.pressure); else strcpy(b3, "-- bar");
    snprintf(b4, sizeof(b4), "%.0f %%", mod);

    drawTile(30,  54, "Flow",       b1, COL_ACCENT);
    drawTile(124, 54, "Return",     b2, COL_CYAN);
    drawTile(30,  114, "Pressure",  b3, COL_TEXT);
    drawTile(124, 114, "Modulation", b4, st.boiler.flame ? COL_AMBER : COL_MUTED);

    // Status pills row
    auto drawMiniPill = [&](int16_t cx, const char *txt, bool on, uint32_t col) {
        _canvas->fillRoundRect(cx - 24, 178, 48, 22, 11, on ? col : COL_CARD);
        _canvas->setFont(&fonts::Font2);
        _canvas->setTextDatum(middle_center);
        _canvas->setTextColor(on ? COL_BG : COL_MUTED);
        _canvas->drawString(txt, cx, 189);
    };

    drawMiniPill(66,  "FLM",  st.boiler.flame, COL_ACCENT);
    drawMiniPill(120, "HEAT", st.boiler.chMode || st.boiler.ch2Mode, COL_GREEN);
    drawMiniPill(174, st.boiler.fault ? "ERR!" : "DHW", st.boiler.fault || st.boiler.dhwMode,
                 st.boiler.fault ? COL_RED : COL_CYAN);
}

void RemoteUI::drawMetricsScreen(const OTStatus &st) {
    _canvas->fillArc(120, 120, 118, 113, 0, 360, COL_TRACK);

    int count = (int)st.metricCount;
    if (count > 0 && _selectedMetric >= count) {
        _selectedMetric = count - 1;
    }

    // Right-side scroll indicator arc
    if (count > 1) {
        float span = 90.0f;
        float thumb = max(12.0f, span / (float)count);
        float pos = (span - thumb) * ((float)_selectedMetric / (float)(count - 1));
        float startA = 315.0f + pos;
        _canvas->fillArc(120, 120, 118, 112, startA, startA + thumb, COL_CYAN);
    }

    _canvas->setTextDatum(middle_center);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextColor(COL_CYAN);
    _canvas->drawString("METRICS", 120, 30);

    if (count == 0) {
        _canvas->setFont(&fonts::FreeSans9pt7b);
        _canvas->setTextColor(COL_MUTED);
        _canvas->drawString("No extra metrics", 120, 120);
        return;
    }

    // Position counter
    char idxBuf[16];
    snprintf(idxBuf, sizeof(idxBuf), "%d / %d", _selectedMetric + 1, count);
    _canvas->setFont(&fonts::Font2);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString(idxBuf, 120, 48);

    // Previous item (top)
    if (count > 1) {
        const MetricItem &prev = st.metrics[(_selectedMetric - 1 + count) % count];
        _canvas->fillRoundRect(40, 62, 160, 26, 10, COL_CARD);
        _canvas->setFont(&fonts::Font2);
        _canvas->setTextDatum(middle_left);
        _canvas->setTextColor(COL_MUTED);
        _canvas->drawString(prev.label, 50, 75);
        _canvas->setTextDatum(middle_right);
        _canvas->setTextColor(0x94A3B8);
        _canvas->drawString(prev.value, 190, 75);
    }

    // Active focused item (center)
    const MetricItem &cur = st.metrics[_selectedMetric];
    _canvas->fillRoundRect(22, 95, 196, 58, 14, COL_CARD);
    _canvas->drawRoundRect(22, 95, 196, 58, 14, cur.color);
    drawMetricHistory(findMetricHistory(cur.label), cur.color);
    _canvas->setTextDatum(top_center);
    _canvas->setFont(&fonts::FreeSans9pt7b);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString(cur.label, 120, 102);

    _canvas->setTextDatum(bottom_center);
    _canvas->setFont(&fonts::FreeSansBold12pt7b);
    _canvas->setTextColor(cur.color);
    _canvas->drawString(cur.value, 120, 147);

    // Next item (bottom)
    if (count > 1) {
        const MetricItem &nxt = st.metrics[(_selectedMetric + 1) % count];
        _canvas->fillRoundRect(40, 160, 160, 26, 10, COL_CARD);
        _canvas->setFont(&fonts::Font2);
        _canvas->setTextDatum(middle_left);
        _canvas->setTextColor(COL_MUTED);
        _canvas->drawString(nxt.label, 50, 173);
        _canvas->setTextDatum(middle_right);
        _canvas->setTextColor(0x94A3B8);
        _canvas->drawString(nxt.value, 190, 173);
    }
}

void RemoteUI::drawActionsScreen(const OTStatus &st) {
    uint8_t ch = _cfg->activeCircuit;
    _canvas->fillArc(120, 120, 118, 113, 0, 360, COL_TRACK);

    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextDatum(middle_center);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("QUICK ACTIONS", 120, 32);

    String modeStr = st.hc[ch].ctrlMode;
    modeStr.toUpperCase();

    String labels[4] = {
        (st.hc[ch].turboDuration > 0) ? ("Turbo OFF (" + String(st.hc[ch].turboDuration) + "m)") : "Turbo +5C (30m)",
        "Circuit: HC" + String(ch + 1),
        String("Summer: ") + (st.boiler.summerMode ? "ON" : "OFF"),
        "Mode: " + modeStr
    };

    uint32_t accent[4] = {
        (st.hc[ch].turboDuration > 0) ? COL_ACCENT : COL_AMBER,
        COL_CYAN,
        st.boiler.summerMode ? COL_AMBER : COL_MUTED,
        modeToColor(st.hc[ch].ctrlMode)
    };

    for (int i = 0; i < 4; ++i) {
        int16_t y = 52 + i * 36;
        bool sel = (i == (int)_selectedAction);
        int16_t w = (i == 0 || i == 3) ? 168 : 196;
        int16_t x = 120 - w / 2;

        _canvas->fillRoundRect(x, y, w, 30, 12, sel ? accent[i] : COL_CARD);
        if (!sel) {
            _canvas->drawRoundRect(x, y, w, 30, 12, 0x293548);
        }
        _canvas->setFont(&fonts::FreeSansBold9pt7b);
        _canvas->setTextDatum(middle_center);
        _canvas->setTextColor(sel ? COL_BG : COL_TEXT);
        _canvas->drawString(labels[i], 120, y + 15);
    }
}

void RemoteUI::drawInfoScreen(const OTStatus &st, bool wifiConnected, const String &ipStr) {
    _canvas->fillArc(120, 120, 118, 113, 0, 360, wifiConnected && st.online ? COL_GREEN : COL_RED);

    _canvas->setTextDatum(middle_center);
    _canvas->setFont(&fonts::FreeSansBold9pt7b);
    _canvas->setTextColor(COL_ACCENT);
    _canvas->drawString("OTthing Panel", 120, 42);

    _canvas->setFont(&fonts::Font2);
    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString(String("Target: ") + hw::TARGET_NAME, 120, 62);

    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("Panel IP (Setup):", 120, 82);
    _canvas->setTextColor(COL_TEXT);
    _canvas->drawString(wifiConnected ? ipStr : "Disconnected", 120, 98);

    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("OTThing Target:", 120, 118);
    _canvas->setTextColor(COL_CYAN);
    _canvas->drawString(_cfg->otHost, 120, 134);

    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("API Status:", 120, 154);
    String apiStr = st.online ? ("Online (FW " + st.fwVersion + ")")
                              : (st.authFailed ? "Auth required" : "Offline (HTTP " + String(st.lastHttpCode) + ")");
    _canvas->setTextColor(st.online ? COL_GREEN : COL_RED);
    _canvas->drawString(apiStr, 120, 170);

    _canvas->setTextColor(COL_MUTED);
    _canvas->drawString("Hold 4s: Setup AP", 120, 194);
}

void RemoteUI::update(const OTStatus &status, bool apMode, bool wifiConnected, const String &ipStr) {
    _lastStatus = status;
    recordMetricHistory(status);
    uint32_t now = millis();
    if (_roomEditAwaitingStatus && !_roomEditPending) {
        float reported = status.hc[_roomEditCircuit].roomSetpoint;
        if (status.online && status.hc[_roomEditCircuit].valid && isfinite(reported) &&
            fabsf(reported - _roomEditValue) < 0.05f) {
            _roomEditAwaitingStatus = false;
        } else if (now - _roomEditSentMs >= SETPOINT_CONFIRM_TIMEOUT_MS) {
            _roomEditAwaitingStatus = false;
            showToast("HC" + String(_roomEditCircuit + 1) + " Set not confirmed");
        }
    }
    if (_dhwEditAwaitingStatus && !_dhwEditPending) {
        float reported = status.dhw.setpoint;
        if (status.online && status.dhw.valid && isfinite(reported) &&
            fabsf(reported - _dhwEditValue) < 0.05f) {
            _dhwEditAwaitingStatus = false;
        } else if (now - _dhwEditSentMs >= SETPOINT_CONFIRM_TIMEOUT_MS) {
            _dhwEditAwaitingStatus = false;
            showToast("DHW Set not confirmed");
        }
    }
    if (_flowEditAwaitingStatus && !_flowEditPending) {
        float reported = status.hc[_flowEditCircuit].flowSetpoint;
        if (status.online && status.hc[_flowEditCircuit].valid && isfinite(reported) &&
            fabsf(reported - _flowEditValue) < 0.05f) {
            _flowEditAwaitingStatus = false;
        } else if (now - _flowEditSentMs >= SETPOINT_CONFIRM_TIMEOUT_MS) {
            _flowEditAwaitingStatus = false;
            showToast("HC" + String(_flowEditCircuit + 1) + " Flow not confirmed");
        }
    }
    flushPendingEdits(false);

    if (now - _lastFrameMs < 33) { // ~30 FPS smooth refresh
        return;
    }
    _lastFrameMs = now;

    _canvas->fillScreen(COL_BG);

    if (apMode) {
        drawSetupApScreen();
    } else {
        switch (_screen) {
            case ScreenId::THERMOSTAT: drawThermostatScreen(status); break;
            case ScreenId::DHW:        drawDhwScreen(status); break;
            case ScreenId::FLOW_SETPOINT: drawFlowSetpointScreen(status); break;
            case ScreenId::BOILER:     drawBoilerScreen(status); break;
            case ScreenId::METRICS:    drawMetricsScreen(status); break;
            case ScreenId::ACTIONS:    drawActionsScreen(status); break;
            case ScreenId::INFO:       drawInfoScreen(status, wifiConnected, ipStr); break;
            default:                   drawThermostatScreen(status); break;
        }
        drawPageDots();
        drawToast();
    }

    _canvas->pushSprite(0, 0);
}
