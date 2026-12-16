#include "web_setup.h"
#include "hw_config.h"
#include <WiFi.h>

WebSetup webSetup;

void WebSetup::begin(AppConfig *cfg) {
    _cfg = cfg;
    if (!_serverStarted) {
        _server.on("/", HTTP_GET, [this]() { handleRoot(); });
        _server.on("/save", HTTP_POST, [this]() { handleSave(); });
        _server.onNotFound([this]() {
            if (_apMode) {
                _server.sendHeader("Location", "http://192.168.4.1/", true);
                _server.send(302, "text/plain", "");
            } else {
                _server.send(404, "text/plain", "Not Found");
            }
        });
        _server.begin();
        _serverStarted = true;
    }
}

void WebSetup::startApMode() {
    if (_apMode) return;
    WiFi.disconnect(true, false);
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID);
    delay(100);
    _dns.start(53, "*", WiFi.softAPIP());
    _apMode = true;
}

void WebSetup::stopApMode() {
    if (!_apMode) return;
    _dns.stop();
    WiFi.softAPdisconnect(true);
    _apMode = false;
}

bool WebSetup::consumeConfigChanged() {
    if (_configChanged) {
        _configChanged = false;
        return true;
    }
    return false;
}

void WebSetup::loop() {
    if (_apMode) {
        _dns.processNextRequest();
    }
    _server.handleClient();
}

String WebSetup::htmlEscape(const String &s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); ++i) {
        switch (s[i]) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default:  out += s[i]; break;
        }
    }
    return out;
}

void WebSetup::handleRoot() {
    String html;
    html.reserve(3200);
    html += F("<!DOCTYPE html><html lang='en'><head><meta charset='utf-8'>"
              "<meta name='viewport' content='width=device-width,initial-scale=1'>"
              "<title>OTthing Panel Setup</title><style>"
              "body{font-family:system-ui,sans-serif;background:#11161d;color:#e8eef5;margin:0;padding:20px}"
              ".card{max-width:420px;margin:0 auto;background:#1b232e;border-radius:16px;padding:20px;box-shadow:0 8px 24px rgba(0,0,0,.4)}"
              "h1{margin:0 0 6px;font-size:1.35rem;color:#ff9442}"
              "p.sub{margin:0 0 18px;color:#8fa1b5;font-size:.9rem}"
              "label{display:block;margin:12px 0 4px;font-size:.85rem;color:#b8c7d8}"
              "input,select{width:100%;box-sizing:border-box;padding:10px;border-radius:8px;border:1px solid #303d4e;background:#11161d;color:#fff;font-size:1rem}"
              ".row{display:flex;gap:10px}.row>div{flex:1}"
              "button{width:100%;margin-top:20px;padding:12px;border:0;border-radius:10px;background:#ff7a1a;color:#fff;font-weight:700;font-size:1rem;cursor:pointer}"
              "button:hover{background:#ff9442}"
              "</style></head><body><div class='card'>"
              "<h1>OTthing Panel</h1><p class='sub'>");
    html += hw::TARGET_NAME;
    html += F(" &middot; Configuration</p><form method='POST' action='/save'>");

    html += F("<label>WiFi SSID</label><input name='ssid' value='");
    html += htmlEscape(_cfg->wifiSsid);
    html += F("' placeholder='MyWiFi'>");

    html += F("<label>WiFi Password</label><input type='password' name='pass' value='");
    html += htmlEscape(_cfg->wifiPass);
    html += F("' placeholder='Password'>");

    html += F("<div class='row'><div><label>OTThing Host / IP</label><input name='othost' value='");
    html += htmlEscape(_cfg->otHost);
    html += F("' placeholder='otthing.local'></div><div style='max-width:95px'><label>Port</label><input type='number' name='otport' value='");
    html += String(_cfg->otPort);
    html += F("'></div></div>");

    html += F("<label>OTThing UI Password (optional)</label><input type='password' name='otpass' value='");
    html += htmlEscape(_cfg->otPassword);
    html += F("' placeholder='Leave empty if disabled'>");

    html += F("<label>Default Heating Circuit</label><select name='circuit'>"
              "<option value='0'");
    if (_cfg->activeCircuit == 0) html += F(" selected");
    html += F(">Heating Circuit 1 (HC1)</option><option value='1'");
    if (_cfg->activeCircuit == 1) html += F(" selected");
    html += F(">Heating Circuit 2 (HC2)</option></select>");

    html += F("<div class='row'><div><label>Display Brightness (25-255)</label><input type='number' min='25' max='255' name='bright' value='");
    html += String(_cfg->brightness);
    html += F("'></div><div><label>Dim Timeout (sec, 0=Off)</label><input type='number' min='0' max='3600' name='dimsec' value='");
    html += String(_cfg->dimTimeoutS);
    html += F("'></div></div>");

    html += F("<div class='row'><div><label>Dim Brightness (0-255)</label><input type='number' min='0' max='255' name='dimbr' value='");
    html += String(_cfg->dimBrightness);
    html += F("'></div><div><label>");
    html += hw::HAS_BUZZER ? F("Buzzer Feedback (0=Off)") : F("Ambient LED (0-255)");
    html += F("</label><input type='number' min='0' max='255' name='ledbr' value='");
    html += String(_cfg->ledBrightness);
    html += F("'></div></div>");

    html += F("<button type='submit'>Save &amp; Connect</button></form></div></body></html>");

    _server.send(200, "text/html; charset=utf-8", html);
}

void WebSetup::handleSave() {
    if (_server.hasArg("ssid"))   _cfg->wifiSsid = _server.arg("ssid");
    if (_server.hasArg("pass"))   _cfg->wifiPass = _server.arg("pass");
    if (_server.hasArg("othost")) {
        String h = _server.arg("othost");
        h.trim();
        if (!h.isEmpty()) _cfg->otHost = h;
    }
    if (_server.hasArg("otport")) {
        int p = _server.arg("otport").toInt();
        _cfg->otPort = (p > 0 && p <= 65535) ? (uint16_t)p : 80;
    }
    if (_server.hasArg("otpass")) _cfg->otPassword = _server.arg("otpass");
    if (_server.hasArg("circuit")) _cfg->activeCircuit = _server.arg("circuit").toInt() > 0 ? 1 : 0;
    if (_server.hasArg("bright"))  _cfg->brightness = (uint8_t)constrain(_server.arg("bright").toInt(), 25, 255);
    if (_server.hasArg("dimbr"))   _cfg->dimBrightness = (uint8_t)constrain(_server.arg("dimbr").toInt(), 0, 255);
    if (_server.hasArg("dimsec"))  _cfg->dimTimeoutS = (uint16_t)constrain(_server.arg("dimsec").toInt(), 0, 3600);
    if (_server.hasArg("ledbr"))   _cfg->ledBrightness = (uint8_t)constrain(_server.arg("ledbr").toInt(), 0, 255);

    configStore.save(*_cfg);
    _configChanged = true;

    _server.send(200, "text/html; charset=utf-8",
        F("<!DOCTYPE html><html><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
          "<style>body{font-family:system-ui,sans-serif;background:#11161d;color:#e8eef5;display:flex;align-items:center;justify-content:center;height:100vh;margin:0}"
          ".box{background:#1b232e;padding:28px;border-radius:16px;text-align:center;max-width:340px}"
          "h2{color:#4cd964;margin:0 0 8px}</style></head>"
          "<body><div class='box'><h2>Saved!</h2><p>OTthing Panel is now connecting to WiFi &amp; OTThing...</p></div></body></html>"));
}
