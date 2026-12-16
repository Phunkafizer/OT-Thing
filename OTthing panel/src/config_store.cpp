#include "config_store.h"
#include <Preferences.h>

ConfigStore configStore;

static const char *NVS_NAMESPACE = "otremote";

void ConfigStore::begin() {
}

void ConfigStore::load(AppConfig &cfg) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, true)) {
        return;
    }

    cfg.wifiSsid      = prefs.getString("ssid", "");
    cfg.wifiPass      = prefs.getString("pass", "");
    cfg.otHost        = prefs.getString("othost", "otthing.local");
    cfg.otPort        = prefs.getUShort("otport", 80);
    cfg.otPassword    = prefs.getString("otpass", "");
    cfg.activeCircuit = prefs.getUChar("circuit", 0) > 0 ? 1 : 0;
    cfg.brightness    = prefs.getUChar("bright", 220);
    cfg.dimBrightness = prefs.getUChar("dimbr", 30);
    cfg.dimTimeoutS   = prefs.getUShort("dimsec", 60);
    cfg.ledBrightness = prefs.getUChar("ledbr", 90);

    if (cfg.brightness < 25) cfg.brightness = 25;
    if (cfg.otPort == 0) cfg.otPort = 80;
    if (cfg.otHost.isEmpty()) cfg.otHost = "otthing.local";

    prefs.end();
}

void ConfigStore::save(const AppConfig &cfg) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }

    prefs.putString("ssid", cfg.wifiSsid);
    prefs.putString("pass", cfg.wifiPass);
    prefs.putString("othost", cfg.otHost);
    prefs.putUShort("otport", cfg.otPort);
    prefs.putString("otpass", cfg.otPassword);
    prefs.putUChar("circuit", cfg.activeCircuit > 0 ? 1 : 0);
    prefs.putUChar("bright", cfg.brightness < 25 ? 25 : cfg.brightness);
    prefs.putUChar("dimbr", cfg.dimBrightness);
    prefs.putUShort("dimsec", cfg.dimTimeoutS);
    prefs.putUChar("ledbr", cfg.ledBrightness);

    prefs.end();
}

void ConfigStore::saveActiveCircuit(uint8_t circuit) {
    Preferences prefs;
    if (!prefs.begin(NVS_NAMESPACE, false)) {
        return;
    }
    prefs.putUChar("circuit", circuit > 0 ? 1 : 0);
    prefs.end();
}

bool ConfigStore::hasWifiCredentials(const AppConfig &cfg) const {
    return !cfg.wifiSsid.isEmpty();
}
