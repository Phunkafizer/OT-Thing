#include "ot_client.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

OTClient otClient;

static constexpr uint32_t POLL_INTERVAL_MS = 3000;
static constexpr uint32_t HTTP_TIMEOUT_MS  = 3500;

void OTClient::begin() {
    _mutex = xSemaphoreCreateMutex();
    _cmdQueue = xQueueCreate(12, sizeof(OTCommand));
}

void OTClient::setTarget(const String &host, uint16_t port, const String &password) {
    if (xSemaphoreTake(_mutex, portMAX_DELAY) == pdTRUE) {
        _host = host;
        _port = port == 0 ? 80 : port;
        _password = password;
        _sessionCookie = "";
        _forcePoll = true;
        xSemaphoreGive(_mutex);
    }
}

bool OTClient::queueSet(const char *key, const String &value) {
    if (!_cmdQueue) return false;
    OTCommand cmd = {};
    strlcpy(cmd.key, key, sizeof(cmd.key));
    strlcpy(cmd.value, value.c_str(), sizeof(cmd.value));
    return xQueueSend(_cmdQueue, &cmd, 0) == pdTRUE;
}

OTStatus OTClient::getStatus() {
    OTStatus snap;
    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        snap = _status;
        xSemaphoreGive(_mutex);
    }
    return snap;
}

String OTClient::buildUrl(const String &path) const {
    String url = "http://";
    url += _host;
    if (_port != 80) {
        url += ':';
        url += String(_port);
    }
    url += path;
    return url;
}

String OTClient::urlEncode(const String &s) {
    String out;
    out.reserve(s.length() + 8);
    const char *hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

bool OTClient::login() {
    String pwd;
    if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        pwd = _password;
        xSemaphoreGive(_mutex);
    }
    if (pwd.isEmpty()) {
        return false;
    }

    WiFiClient client;
    HTTPClient http;
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(false);

    const char *headers[] = {"Set-Cookie"};
    http.collectHeaders(headers, 1);

    if (!http.begin(client, buildUrl("/auth/login"))) {
        return false;
    }
    http.addHeader("Content-Type", "application/x-www-form-urlencoded");
    String body = "password=" + urlEncode(pwd);
    int code = http.POST(body);

    bool ok = false;
    if (code == 200) {
        String cookie = http.header("Set-Cookie");
        int idx = cookie.indexOf("OTSESSID=");
        if (idx >= 0) {
            int end = cookie.indexOf(';', idx);
            String token = (end > idx) ? cookie.substring(idx, end) : cookie.substring(idx);
            if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                _sessionCookie = token;
                xSemaphoreGive(_mutex);
            }
            ok = true;
        }
    }
    http.end();
    return ok;
}

bool OTClient::sendSet(const char *key, const char *value) {
    String path = "/set?";
    path += urlEncode(String(key));
    path += '=';
    path += urlEncode(String(value));

    for (int attempt = 0; attempt < 2; ++attempt) {
        WiFiClient client;
        HTTPClient http;
        http.setTimeout(HTTP_TIMEOUT_MS);
        http.setReuse(false);

        if (!http.begin(client, buildUrl(path))) {
            return false;
        }
        if (!_sessionCookie.isEmpty()) {
            http.addHeader("Cookie", _sessionCookie);
        }

        int code = http.GET();
        http.end();

        if (code == 200) {
            return true;
        }
        if (code == 401 && attempt == 0 && login()) {
            continue;
        }
        return false;
    }
    return false;
}

bool OTClient::pollStatus() {
    for (int attempt = 0; attempt < 2; ++attempt) {
        WiFiClient client;
        HTTPClient http;
        http.setTimeout(HTTP_TIMEOUT_MS);
        http.setReuse(false);

        if (!http.begin(client, buildUrl("/status"))) {
            return false;
        }
        if (!_sessionCookie.isEmpty()) {
            http.addHeader("Cookie", _sessionCookie);
        }

        int code = http.GET();
        if (code == 401 && attempt == 0) {
            http.end();
            if (login()) {
                continue;
            }
            if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                _status.online = false;
                _status.authFailed = true;
                _status.lastHttpCode = 401;
                xSemaphoreGive(_mutex);
            }
            return false;
        }

        if (code != 200) {
            http.end();
            if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
                _status.online = false;
                _status.authFailed = (code == 401);
                _status.lastHttpCode = code;
                xSemaphoreGive(_mutex);
            }
            return false;
        }

        // Filter JSON to keep RAM usage small and parsing fast
        JsonDocument filter;
        filter["fw_version"] = true;
        filter["dateTime"] = true;
        filter["outsideTemp"]["current"] = true;
        filter["heatercircuit"][0] = true;
        filter["dhw"] = true;
        filter["master"]["status"]["data"]["summer_mode"] = true;
        filter["slave"] = true;
        filter["1wire"] = true;
        filter["BLE"] = true;

        JsonDocument doc;
        DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
        http.end();

        if (err) {
            return false;
        }

        OTStatus next;
        next.online = true;
        next.authFailed = false;
        next.lastHttpCode = 200;
        next.lastUpdateMs = millis();
        next.fwVersion = doc["fw_version"] | "";
        next.dateTime = doc["dateTime"] | "";

        JsonArray hcs = doc["heatercircuit"].as<JsonArray>();
        for (int i = 0; i < 2 && i < (int)hcs.size(); ++i) {
            JsonObject h = hcs[i];
            next.hc[i].valid = true;
            if (!h["roomtemp"].isNull()) next.hc[i].roomTemp = h["roomtemp"].as<float>();
            if (!h["roomsetpoint"].isNull()) next.hc[i].roomSetpoint = h["roomsetpoint"].as<float>();
            if (!h["flowsetpoint"].isNull()) next.hc[i].flowSetpoint = h["flowsetpoint"].as<float>();
            next.hc[i].ctrlMode = h["ctrlMode"] | "auto";
            next.hc[i].roomMode = h["roomMode"] | "heat";
            next.hc[i].action = h["action"] | "off";
            next.hc[i].suspended = h["suspended"] | false;
            next.hc[i].turboShift = h["turbo"]["shift"] | 0.0f;
            next.hc[i].turboDuration = h["turbo"]["duration"] | 0UL;
        }

        JsonObject dhw = doc["dhw"];
        if (!dhw.isNull()) {
            next.dhw.valid = true;
            if (!dhw["setpoint"].isNull()) next.dhw.setpoint = dhw["setpoint"].as<float>();
            next.dhw.ctrlMode = dhw["ctrlMode"] | "heat";
            next.dhw.action = dhw["action"] | "off";
        }

        JsonObject slave = doc["slave"];
        if (!slave.isNull()) {
            next.boiler.connected = slave["connected"] | false;
            JsonObject st = slave["status"];
            next.boiler.flame   = st["flame"] | false;
            next.boiler.fault   = st["fault"] | false;
            next.boiler.chMode  = st["ch_mode"] | false;
            next.boiler.ch2Mode = st["ch2_mode"] | false;
            next.boiler.dhwMode = st["dhw_mode"] | false;
            next.boiler.cooling = st["cooling"] | false;

            if (!slave["flow_t"].isNull())      next.boiler.flowTemp = slave["flow_t"].as<float>();
            if (!slave["flow_t2"].isNull())     next.boiler.flowTemp2 = slave["flow_t2"].as<float>();
            if (!slave["return_t"].isNull())    next.boiler.returnTemp = slave["return_t"].as<float>();
            if (!slave["dhw_t"].isNull())       next.dhw.currentTemp = slave["dhw_t"].as<float>();
            if (!slave["ch_pressure"].isNull()) next.boiler.pressure = slave["ch_pressure"].as<float>();
            if (!slave["rel_mod"].isNull())     next.boiler.modulation = slave["rel_mod"].as<float>();
            if (!slave["outside_t"].isNull())   next.boiler.outsideTemp = slave["outside_t"].as<float>();
        }

        if (!doc["outsideTemp"]["current"].isNull()) {
            next.boiler.outsideTemp = doc["outsideTemp"]["current"].as<float>();
        }

        next.boiler.summerMode = doc["master"]["status"]["data"]["summer_mode"] | false;

        // Collect all dynamically present extra metrics for the Metrics screen
        auto addMetricStr = [&](const char *label, const char *val, uint32_t color) {
            if (next.metricCount >= MAX_METRICS) return;
            MetricItem &m = next.metrics[next.metricCount++];
            strlcpy(m.label, label, sizeof(m.label));
            strlcpy(m.value, val, sizeof(m.value));
            m.color = color;
        };
        auto addFloat = [&](JsonVariant v, const char *label, const char *fmt, uint32_t color) {
            if (v.isNull()) return;
            char buf[16];
            snprintf(buf, sizeof(buf), fmt, v.as<float>());
            addMetricStr(label, buf, color);
        };
        auto addInt = [&](JsonVariant v, const char *label, const char *fmt, uint32_t color) {
            if (v.isNull()) return;
            char buf[16];
            snprintf(buf, sizeof(buf), fmt, v.as<long>());
            addMetricStr(label, buf, color);
        };

        constexpr uint32_t C_ORANGE = 0xFF7A1A;
        constexpr uint32_t C_AMBER  = 0xFFB020;
        constexpr uint32_t C_CYAN   = 0x22C7E5;
        constexpr uint32_t C_GREEN  = 0x34D399;
        constexpr uint32_t C_TEXT   = 0xF1F5F9;
        constexpr uint32_t C_RED    = 0xF43F5E;

        if (!slave.isNull()) {
            addFloat(slave["dhw_flow_rate"],        "DHW Flow Rate",   "%.1f l/m",  C_CYAN);
            addFloat(slave["flow_t"],               "Flow Temp",       "%.1f C",    C_ORANGE);
            addFloat(slave["flow_t2"],              "Flow Temp 2",     "%.1f C",    C_ORANGE);
            addFloat(slave["return_t"],             "Return Temp",     "%.1f C",    C_CYAN);
            addFloat(slave["dhw_t"],                "DHW Temp",        "%.1f C",    C_CYAN);
            addFloat(slave["dhw_t2"],               "DHW Temp 2",      "%.1f C",    C_CYAN);
            addFloat(slave["boiler_heat_ex_t"],     "Heat Exchanger",  "%.1f C",    C_ORANGE);
            addFloat(slave["exhaust_t"],            "Exhaust Temp",    "%.1f C",    C_AMBER);
            addFloat(slave["tr_override"],          "Room Override",   "%.1f C",    C_GREEN);
            addFloat(slave["tr_override2"],         "Room Override 2", "%.1f C",    C_GREEN);
            if (!doc["outsideTemp"]["current"].isNull()) {
                addFloat(doc["outsideTemp"]["current"], "Outside Temp", "%.1f C", C_CYAN);
            } else {
                addFloat(slave["outside_t"],         "Outside Temp",   "%.1f C",    C_CYAN);
            }
            addFloat(slave["ch_pressure"],          "CH Pressure",     "%.2f bar",  C_TEXT);
            addFloat(slave["rel_mod"],              "Modulation",      "%.1f %%",   C_AMBER);
            addFloat(slave["flame_current"],        "Flame Current",   "%.1f uA",   C_ORANGE);

            JsonObject fs = slave["flameStats"];
            if (!fs.isNull()) {
                addFloat(fs["duty"],                "Flame Duty",      "%.1f %%",   C_AMBER);
                addFloat(fs["freq"],                "Flame Cycles/h",  "%.1f /h",   C_AMBER);
                addFloat(fs["currentOnTime"],       "Flame On Now",    "%.1f min",  C_GREEN);
                addFloat(fs["currentOffTime"],      "Flame Off Now",   "%.1f min",  C_CYAN);
                addFloat(fs["lastOnTime"],          "Last Flame On",   "%.1f min",  C_GREEN);
                addFloat(fs["lastOffTime"],         "Last Flame Off",  "%.1f min",  C_CYAN);
                addFloat(fs["onTime"],              "Avg On Time",     "%.1f min",  C_GREEN);
                addFloat(fs["offTime"],             "Avg Off Time",    "%.1f min",  C_CYAN);
            }

            JsonObject bfan = slave["boiler_fan"];
            if (!bfan.isNull()) {
                addInt(bfan["actual"],              "Boiler Fan",      "%ld rpm",   C_CYAN);
                addInt(bfan["setpoint"],            "Boiler Fan Set",  "%ld rpm",   C_TEXT);
            }
            addInt(slave["supply_fan_speed"],       "Supply Fan",      "%ld rpm",   C_CYAN);
            addInt(slave["exhaust_fan_speed"],      "Exhaust Fan",     "%ld rpm",   C_CYAN);

            addInt(slave["rel_vent"],               "Ventilation",     "%ld %%",    C_GREEN);
            addInt(slave["rel_hum_exhaust"],        "Exhaust Hum",     "%ld %%",    C_CYAN);
            addInt(slave["co2_exhaust"],            "Exhaust CO2",     "%ld ppm",   C_AMBER);
            addFloat(slave["supply_inlet_t"],       "Supply Inlet",    "%.1f C",    C_CYAN);
            addFloat(slave["supply_outlet_t"],      "Supply Outlet",   "%.1f C",    C_GREEN);
            addFloat(slave["exhaust_inlet_t"],      "Exhaust Inlet",   "%.1f C",    C_AMBER);
            addFloat(slave["exhaust_outlet_t"],     "Exhaust Outlet",  "%.1f C",    C_TEXT);

            addInt(slave["burner_op_hours"],        "Burner Hours",    "%ld h",     C_AMBER);
            addInt(slave["chpump_op_hours"],        "CH Pump Hours",   "%ld h",     C_GREEN);
            addInt(slave["dhwpump_op_hours"],       "DHW Pump Hours",  "%ld h",     C_CYAN);
            addInt(slave["dhw_burner_op_hours"],    "DHW Burner Hrs",  "%ld h",     C_AMBER);

            addInt(slave["burner_starts"],          "Burner Starts",   "%ld",       C_TEXT);
            addInt(slave["ch_pump_starts"],         "CH Pump Starts",  "%ld",       C_TEXT);
            addInt(slave["dhw_pump_starts"],        "DHW Pump Starts", "%ld",       C_TEXT);
            addInt(slave["dhw_burner_starts"],      "DHW Brn Starts",  "%ld",       C_TEXT);
            addInt(slave["unsuccessful_burner_starts"], "Failed Starts", "%ld",     C_RED);
            addInt(slave["num_flame_signal_low"],   "Low Flame Sig",   "%ld",       C_RED);
            addInt(slave["power_cycles"],           "Power Cycles",    "%ld",       C_TEXT);
            addInt(slave["oem_diag_code"],          "OEM Diag Code",   "%ld",       C_AMBER);
        }

        JsonObject ow = doc["1wire"];
        if (!ow.isNull()) {
            int idx = 1;
            for (JsonPair kv : ow) {
                if (kv.value().is<float>() || kv.value().is<int>()) {
                    char lbl[20];
                    const char *k = kv.key().c_str();
                    size_t klen = strlen(k);
                    snprintf(lbl, sizeof(lbl), "1W %s", (klen > 6) ? (k + klen - 6) : k);
                    addFloat(kv.value(), lbl, "%.1f C", C_GREEN);
                    ++idx;
                }
            }
            (void)idx;
        }

        JsonObject ble = doc["BLE"];
        if (!ble.isNull()) {
            for (JsonPair kv : ble) {
                JsonObject b = kv.value().as<JsonObject>();
                if (b.isNull()) continue;
                const char *k = kv.key().c_str();
                size_t klen = strlen(k);
                const char *tail = (klen > 4) ? (k + klen - 4) : k;
                if (!b["temp"].isNull()) {
                    char lbl[20];
                    snprintf(lbl, sizeof(lbl), "BLE %s Temp", tail);
                    addFloat(b["temp"], lbl, "%.1f C", C_GREEN);
                }
                if (!b["rh"].isNull()) {
                    char lbl[20];
                    snprintf(lbl, sizeof(lbl), "BLE %s Hum", tail);
                    addFloat(b["rh"], lbl, "%.0f %%", C_CYAN);
                }
            }
        }

        if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _status = next;
            xSemaphoreGive(_mutex);
        }
        return true;
    }
    return false;
}

void OTClient::taskLoop() {
    if (WiFi.status() != WL_CONNECTED) {
        if (xSemaphoreTake(_mutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            _status.online = false;
            xSemaphoreGive(_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(250));
        return;
    }

    OTCommand cmd;
    bool sentAny = false;
    while (xQueueReceive(_cmdQueue, &cmd, 0) == pdTRUE) {
        sendSet(cmd.key, cmd.value);
        sentAny = true;
    }

    uint32_t now = millis();
    if (sentAny || _forcePoll || (now - _lastPollMs) >= POLL_INTERVAL_MS) {
        _forcePoll = false;
        _lastPollMs = now;
        pollStatus();
    }

    vTaskDelay(pdMS_TO_TICKS(50));
}
