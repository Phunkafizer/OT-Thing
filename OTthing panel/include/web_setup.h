#pragma once

#include <Arduino.h>
#include <WebServer.h>
#include <DNSServer.h>
#include "config_store.h"

class WebSetup {
public:
    void begin(AppConfig *cfg);
    void startApMode();
    void stopApMode();
    bool isApMode() const { return _apMode; }
    bool consumeConfigChanged();
    void loop();

    static constexpr const char *AP_SSID = "OTthing-Panel";

private:
    void handleRoot();
    void handleSave();
    static String htmlEscape(const String &s);

    WebServer _server{80};
    DNSServer _dns;
    AppConfig *_cfg = nullptr;
    bool _apMode = false;
    bool _configChanged = false;
    bool _serverStarted = false;
};

extern WebSetup webSetup;
