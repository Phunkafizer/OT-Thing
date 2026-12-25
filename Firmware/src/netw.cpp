#include "netw.h"
#include <ESPmDNS.h>
#include <esp_task_wdt.h>
#include "devconfig.h"
#include "devstatus.h"
#include "StatusLed.h"
#include "main.h"

OtNetwork netw;

static const IPAddress apAddress(4, 3, 2, 1);
static const IPAddress apMask(255, 255, 255, 0);

#if defined(DEBUG) || defined(WIFI_DIAGNOSTICS)
#define WIFI_DIAGNOSTICS_ACTIVE

static const char *wifiEventName(const WiFiEvent_t event) {
    switch (event) {
    case ARDUINO_EVENT_WIFI_SCAN_DONE: return "SCAN_DONE";
    case ARDUINO_EVENT_WIFI_STA_START: return "STA_START";
    case ARDUINO_EVENT_WIFI_STA_STOP: return "STA_STOP";
    case ARDUINO_EVENT_WIFI_STA_CONNECTED: return "STA_CONNECTED";
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: return "STA_DISCONNECTED";
    case ARDUINO_EVENT_WIFI_STA_GOT_IP: return "STA_GOT_IP";
    case ARDUINO_EVENT_WIFI_STA_LOST_IP: return "STA_LOST_IP";
    case ARDUINO_EVENT_WIFI_AP_START: return "AP_START";
    case ARDUINO_EVENT_WIFI_AP_STOP: return "AP_STOP";
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED: return "AP_CLIENT_CONNECTED";
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED: return "AP_CLIENT_DISCONNECTED";
    default: return "OTHER";
    }
}

static void logWifiState(const char *reason) {
    uint8_t channel = 0;
    wifi_second_chan_t secondChannel = WIFI_SECOND_CHAN_NONE;
    const esp_err_t channelResult = esp_wifi_get_channel(&channel, &secondChannel);
    Serial.printf("[WiFi] t=%lu %s mode=%u status=%d channel=%u channelErr=%d apClients=%u scanning=%d\n",
                  static_cast<unsigned long>(millis()), reason,
                  static_cast<unsigned>(WiFi.getMode()), static_cast<int>(WiFi.status()),
                  static_cast<unsigned>(channel), static_cast<int>(channelResult),
                  static_cast<unsigned>(WiFi.softAPgetStationNum()), netw.isScanning);
}
#endif

static void wifiEvent(WiFiEvent_t event) {
    #ifdef WIFI_DIAGNOSTICS_ACTIVE
    Serial.printf("[WiFi] event=%s id=%d\n", wifiEventName(event), static_cast<int>(event));
    logWifiState("event");
    #endif
    switch (event) {
    case ARDUINO_EVENT_WIFI_SCAN_DONE:
        netw.isScanning = false;
        #ifdef WIFI_DIAGNOSTICS_ACTIVE
        Serial.printf("[WiFi] scan complete result=%d\n", WiFi.scanComplete());
        logWifiState("scan-complete");
        #endif
        break;

    case ARDUINO_EVENT_WIFI_STA_GOT_IP: {
        String hn = devconfig.getHostname();
        MDNS.begin(hn);
        publishMdnsServices();
        break;
    }

    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        devstatus.numWifiDiscon++;
        MDNS.end();
        if (!configMode && netw.hasStoredWifiCredentials())
            WiFi.reconnect();
        break;

    case ARDUINO_EVENT_WPS_ER_SUCCESS:
        netw.stopWps();
        break;

    case ARDUINO_EVENT_WPS_ER_FAILED:
    case ARDUINO_EVENT_WPS_ER_TIMEOUT:
        netw.stopWps();
        break;

    default:
        break;
    }
}

static bool improvConnectWifi(const char *ssid, const char *password) {
    WiFi.disconnect();
    WiFi.persistent(true);
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid, password);

    uint8_t attempts = 0;
    while (WiFi.status() != WL_CONNECTED && attempts < 30) {
        delay(500);
        esp_task_wdt_reset();
        yield();
        attempts++;
    }

    return WiFi.status() == WL_CONNECTED;
}


bool OtNetwork::begin(const bool forceConfigMode) {
#ifdef WIFI_DIAGNOSTICS_ACTIVE
    logWifiState("begin-enter");
#endif
    wifiEventId = WiFi.onEvent(wifiEvent);
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
    WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);

    String hn = devconfig.getHostname();
    WiFi.setHostname(hn.c_str());
    WiFi.mode(WIFI_STA);
#ifdef WIFI_DIAGNOSTICS_ACTIVE
    logWifiState("begin-sta-mode");
#endif

    const bool hasWifiCredentials = hasStoredWifiCredentials();
    const bool cfgMode = forceConfigMode || !hasWifiCredentials;
    #ifdef WIFI_DIAGNOSTICS_ACTIVE
    Serial.printf("[WiFi] begin forceConfig=%d storedCredentials=%d configMode=%d\n",
                  forceConfigMode, hasWifiCredentials, cfgMode);
    #endif

    if (cfgMode) {
        WiFi.persistent(false);
        WiFi.mode(hasWifiCredentials ? WIFI_AP_STA : WIFI_AP);
        const bool apConfigOk = WiFi.softAPConfig(apAddress, apAddress, apMask);
        const bool apStarted = WiFi.softAP(F(AP_SSID), F(AP_PASSWORD));
        #ifdef WIFI_DIAGNOSTICS_ACTIVE
        Serial.printf("[WiFi] softAP config=%d start=%d\n", apConfigOk, apStarted);
        logWifiState("begin-softap");
        #else
        static_cast<void>(apConfigOk);
        static_cast<void>(apStarted);
        #endif
        
        //dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
        //dnsServer.start(53, "*", apAddress);

        WiFi.setAutoReconnect(false);
        WiFi.persistent(true);

        String improvUrl = F("http://");
        improvUrl += HOSTNAME;
        improvUrl += F(".local/");

        improvBle.setDeviceInfo(
            ImprovTypes::ChipFamily::CF_ESP32_C3,
            HOSTNAME,
            BUILD_VERSION,
            HOSTNAME,
            improvUrl.c_str()
        );
        improvBle.setCustomConnectWiFi(improvConnectWifi);
    }
    else
        WiFi.mode(WIFI_STA);

    if (!cfgMode) {
        WiFi.begin();
        #ifdef WIFI_DIAGNOSTICS_ACTIVE
        logWifiState("begin-connect-requested");
        #endif
    }

    return cfgMode;
}

void OtNetwork::loop() {
    //dnsServer.processNextRequest();
}

void OtNetwork::end() {
    WiFi.removeEvent(wifiEventId);
}

bool OtNetwork::startWps() {
    if (wpsActive)
        return false;

    #ifdef DEBUG
        Serial.println(F("Starting WPS..."));
    #endif
    
    statusLed.set(StatusLed::LED_WPS);

    wpscfg.wps_type = WPS_TYPE_PBC;
    strcpy(wpscfg.factory_info.manufacturer, PSTR("Seegel Systeme"));
    strcpy(wpscfg.factory_info.model_name, PSTR("OTthing"));
    strcpy(wpscfg.factory_info.device_name, PSTR("OTthing"));

    WiFi.mode(WIFI_AP_STA);
#ifdef WIFI_DIAGNOSTICS_ACTIVE
    logWifiState("wps-start-mode");
#endif

    // Initialize and start WPS
    const esp_err_t err = esp_wifi_wps_enable(&wpscfg);

    if (err != ESP_OK)
        return false;

    wpsActive = true;
    return esp_wifi_wps_start(0) == ESP_OK;
}

void OtNetwork::stopWps() {
    esp_wifi_wps_disable();

    if (configMode)
        WiFi.mode(hasStoredWifiCredentials() ? WIFI_AP_STA : WIFI_AP);
    else
        WiFi.mode(WIFI_STA);

    #ifdef WIFI_DIAGNOSTICS_ACTIVE
    logWifiState("wps-stopped");
    #endif

    statusLed.set(StatusLed::LED_NORMAL);
    wpsActive = false;
}

bool OtNetwork::startScan() {
    if (isScanning) {
        #ifdef WIFI_DIAGNOSTICS_ACTIVE
        logWifiState("scan-already-running");
        #endif
        return false;
    }

#ifdef WIFI_DIAGNOSTICS_ACTIVE
    logWifiState("scan-request");
#endif
    WiFi.scanDelete();
    isScanning = WiFi.scanNetworks(true, false, false, 150) == WIFI_SCAN_RUNNING;
#ifdef WIFI_DIAGNOSTICS_ACTIVE
    Serial.printf("[WiFi] scan start accepted=%d\n", isScanning);
    logWifiState("scan-start-result");
#endif
    return isScanning;
}

bool OtNetwork::hasStoredWifiCredentials() {
    wifi_config_t conf = {};
    return esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK && conf.sta.ssid[0] != 0;
}