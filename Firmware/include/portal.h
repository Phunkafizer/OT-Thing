#ifndef _portal_h
#define _portal_h

#include <Arduino.h>
#include <atomic>

class AsyncWebServerRequest;

class Portal {
private:
    String confBuf;
    String sessionToken;
    uint32_t sessionExpiryMs;
    bool configModeActive;
    bool reboot;
    bool updateEnable;
    std::atomic<uint32_t> droppedWebSocketMessages{0};
    std::atomic<uint32_t> rejectedWebSocketHandshakes{0};
    bool hasValidSession(AsyncWebServerRequest *request);
    bool ensureAuthorized(AsyncWebServerRequest *request);
    String createSessionToken() const;
    void startSession(AsyncWebServerRequest *request);
    void clearSession(AsyncWebServerRequest *request);
public:
    Portal();
    void begin(bool configMode);
    void loop();
    void textAll(String text);
    uint32_t getDroppedWebSocketMessages() const;
    uint32_t getRejectedWebSocketHandshakes() const;
};

extern Portal portal;
#endif