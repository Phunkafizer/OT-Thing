#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/queue.h>
#include "config_store.h"

struct HeaterCircuitStatus {
    bool valid = false;
    float roomTemp = NAN;
    float roomSetpoint = 21.0f;
    float flowSetpoint = NAN;
    String ctrlMode = "auto";
    String roomMode = "heat";
    String action = "off";
    bool suspended = false;
    float turboShift = 0.0f;
    uint32_t turboDuration = 0;
};

struct DhwStatus {
    bool valid = false;
    float setpoint = 50.0f;
    float currentTemp = NAN;
    String ctrlMode = "heat";
    String action = "off";
};

struct BoilerStatus {
    bool connected = false;
    bool flame = false;
    bool fault = false;
    bool chMode = false;
    bool ch2Mode = false;
    bool dhwMode = false;
    bool cooling = false;
    bool summerMode = false;
    float flowTemp = NAN;
    float flowTemp2 = NAN;
    float returnTemp = NAN;
    float pressure = NAN;
    float modulation = 0.0f;
    float outsideTemp = NAN;
};

struct MetricItem {
    char label[20];
    char value[16];
    uint32_t color;
};

static constexpr uint8_t MAX_METRICS = 48;

struct OTStatus {
    bool online = false;
    bool authFailed = false;
    int lastHttpCode = 0;
    uint32_t lastUpdateMs = 0;
    String fwVersion;
    String dateTime;
    HeaterCircuitStatus hc[2];
    DhwStatus dhw;
    BoilerStatus boiler;
    uint8_t metricCount = 0;
    MetricItem metrics[MAX_METRICS] = {};
};

struct OTCommand {
    char key[24];
    char value[24];
};

class OTClient {
public:
    void begin();
    void setTarget(const String &host, uint16_t port, const String &password);

    // Non-blocking: enqueues a /set?key=value request for the network task
    bool queueSet(const char *key, const String &value);

    // Thread-safe snapshot of latest OTThing status
    OTStatus getStatus();

    // Called from network task on Core 0
    void taskLoop();

private:
    bool login();
    bool sendSet(const char *key, const char *value);
    bool pollStatus();
    String buildUrl(const String &path) const;
    static String urlEncode(const String &s);

    SemaphoreHandle_t _mutex = nullptr;
    QueueHandle_t _cmdQueue = nullptr;

    String _host = "otthing.local";
    uint16_t _port = 80;
    String _password;
    String _sessionCookie;

    OTStatus _status;
    uint32_t _lastPollMs = 0;
    bool _forcePoll = true;
};

extern OTClient otClient;
