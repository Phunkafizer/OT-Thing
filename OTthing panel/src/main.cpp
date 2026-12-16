#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "hw_config.h"
#include "config_store.h"
#include "display_driver.h"
#include "touch_driver.h"
#include "encoder_driver.h"
#include "ambient_leds.h"
#include "ot_client.h"
#include "web_setup.h"
#include "ui.h"

static AppConfig appConfig;
static PanelDisplay display;
static TouchDriver touch;
static EncoderDriver encoder;
static AmbientLeds ambientLeds;
static RemoteUI ui;

static uint32_t lastActivityMs = 0;
static bool screenDimmed = false;
static uint32_t wifiConnectStartMs = 0;
static bool wifiConnecting = false;
static bool mdnsStarted = false;

static void netTask(void *param) {
    for (;;) {
        otClient.taskLoop();
    }
}

static void wakeDisplay() {
    lastActivityMs = millis();
    if (screenDimmed) {
        screenDimmed = false;
        display.setBrightness(appConfig.brightness);
    }
}

static void startWifiSta() {
    webSetup.stopApMode();
    mdnsStarted = false;
    WiFi.setHostname("otthing-panel");
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(appConfig.wifiSsid.c_str(), appConfig.wifiPass.c_str());
    wifiConnecting = true;
    wifiConnectStartMs = millis();
}

static AmbientState computeAmbientState(const OTStatus &st) {
    if (webSetup.isApMode()) return AmbientState::SETUP_AP;
    if (WiFi.status() != WL_CONNECTED || !st.online) return AmbientState::OFFLINE;
    if (st.boiler.fault) return AmbientState::FAULT;
    if (st.boiler.flame) return AmbientState::FLAME;
    if (st.boiler.dhwMode) return AmbientState::DHW;
    if (st.boiler.cooling) return AmbientState::COOLING;
    return screenDimmed ? AmbientState::OFF : AmbientState::IDLE;
}

void setup() {
    Serial.begin(115200);

#if defined(TARGET_M5STACK_DIAL)
    // Keep M5Stack Dial powered on battery
    pinMode(hw::PIN_POWER_HOLD, OUTPUT);
    digitalWrite(hw::PIN_POWER_HOLD, HIGH);
#else
    // Enable board power outputs per Elecrow CrowPanel 1.28" reference
    pinMode(hw::PIN_POWER_OUT1, OUTPUT);
    pinMode(hw::PIN_POWER_OUT2, OUTPUT);
    pinMode(hw::PIN_POWER_LED, OUTPUT);
    digitalWrite(hw::PIN_POWER_OUT1, HIGH);
    digitalWrite(hw::PIN_POWER_OUT2, HIGH);
    digitalWrite(hw::PIN_POWER_LED, LOW);
#endif

    configStore.begin();
    configStore.load(appConfig);

    display.init();
    display.setRotation(0);
    display.setBrightness(appConfig.brightness);
    display.fillScreen(0x0B0F17);

    touch.begin();
    encoder.begin();
    ambientLeds.begin();
    ambientLeds.setBrightness(appConfig.ledBrightness);

    otClient.begin();
    otClient.setTarget(appConfig.otHost, appConfig.otPort, appConfig.otPassword);

    ui.begin(&display, &appConfig, &ambientLeds);
    webSetup.begin(&appConfig);

    if (configStore.hasWifiCredentials(appConfig)) {
        startWifiSta();
    } else {
        webSetup.startApMode();
    }

    lastActivityMs = millis();

    // Run HTTP polling & commands on Core 0 so UI + encoder stay silky smooth on Core 1
    xTaskCreatePinnedToCore(netTask, "ot_net", 8192, nullptr, 1, nullptr, 0);
}

void loop() {
    webSetup.loop();

    if (webSetup.consumeConfigChanged()) {
        ambientLeds.setBrightness(appConfig.ledBrightness);
        display.setBrightness(appConfig.brightness);
        otClient.setTarget(appConfig.otHost, appConfig.otPort, appConfig.otPassword);
        if (configStore.hasWifiCredentials(appConfig)) {
            startWifiSta();
        }
        wakeDisplay();
        ui.showToast("Config saved");
    }

    // Fallback to Setup AP if WiFi fails to connect within 20 s on startup
    if (wifiConnecting) {
        if (WiFi.status() == WL_CONNECTED) {
            wifiConnecting = false;
            if (!mdnsStarted) {
                MDNS.begin("otthing-panel");
                mdnsStarted = true;
            }
            ui.showToast("WiFi connected");
        } else if (millis() - wifiConnectStartMs > 20000) {
            wifiConnecting = false;
            webSetup.startApMode();
        }
    }

    // Rotary encoder input
    int32_t delta = encoder.readDelta();
    if (delta != 0) {
        bool wasDimmed = screenDimmed;
        wakeDisplay();
        if (!wasDimmed && !webSetup.isApMode()) {
            ambientLeds.tickClick();
            ui.onEncoderDelta(delta);
        }
    }

    // Push button input
    ButtonEvent btn = encoder.pollButton();
    if (btn != ButtonEvent::NONE) {
        bool wasDimmed = screenDimmed;
        wakeDisplay();
        if (btn == ButtonEvent::LONG_PRESS) {
            if (webSetup.isApMode() && configStore.hasWifiCredentials(appConfig)) {
                startWifiSta();
                ui.showToast("Connecting WiFi...");
            } else {
                webSetup.startApMode();
            }
        } else if (!wasDimmed && !webSetup.isApMode()) {
            ui.onButtonEvent(btn);
        }
    }

    // Touch input
    TouchEvent tev = touch.poll();
    if (tev.type != TouchEventType::NONE) {
        bool wasDimmed = screenDimmed;
        wakeDisplay();
        if (!wasDimmed && !webSetup.isApMode()) {
            ui.onTouchEvent(tev);
        }
    }

    // Auto-dim display after configured inactivity
    if (appConfig.dimTimeoutS > 0 && !screenDimmed && !webSetup.isApMode()) {
        if ((millis() - lastActivityMs) >= (uint32_t)appConfig.dimTimeoutS * 1000UL) {
            screenDimmed = true;
            display.setBrightness(appConfig.dimBrightness);
        }
    }

    OTStatus status = otClient.getStatus();
    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    String ipStr = wifiOk ? WiFi.localIP().toString() : "";

    ui.update(status, webSetup.isApMode(), wifiOk, ipStr);
    ambientLeds.update(computeAmbientState(status));

    delay(5);
}
