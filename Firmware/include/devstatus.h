#ifndef _devstatus_h
#define _devstatus_h

#include <Arduino.h>
#include <ArduinoJson.h>
#include <ESPAsyncWebServer.h>
#include <atomic>
#include "util.h"

extern PGM_P STR_STATKEY_MASTER PROGMEM;
extern PGM_P STR_STATKEY_SLAVE PROGMEM;
extern PGM_P STR_STATKEY_ROOMUNIT PROGMEM;
extern PGM_P STR_STATKEY_ROOMCOMPINTEGRATOR PROGMEM;
extern PGM_P STR_STATKEY_ROOMTEMP PROGMEM;
extern PGM_P STR_STATKEY_ROOMSETPOINT PROGMEM;
extern PGM_P STR_STATKEY_CTRLMODE PROGMEM;
extern PGM_P STR_STATKEY_FLOWMIN PROGMEM;
extern PGM_P STR_STATKEY_OVERRIDE_TEMP PROGMEM;
extern PGM_P STR_STATKEY_FLOWOFFSET PROGMEM;
extern PGM_P STR_STATKEY_OVERRIDE_ON PROGMEM;
extern PGM_P STR_STATKEY_OVERRIDE PROGMEM;
extern PGM_P STR_STATKEY_ACTION PROGMEM;
extern PGM_P STR_STATKEY_DHW PROGMEM;
extern PGM_P STR_STATKEY_VENT PROGMEM;
extern PGM_P STR_STATKEY_SETPOINT PROGMEM;
extern PGM_P STR_STATKEY_RETURNLIMITINTEGRATOR PROGMEM;
extern PGM_P STR_STATKEY_ROOMACTION PROGMEM;
extern PGM_P STR_STATKEY_ROOMMODE PROGMEM;
extern PGM_P STR_STATKEY_SUSPENDED PROGMEM;
extern PGM_P STR_STATKEY_SUMMERMODE PROGMEM;
extern PGM_P STR_STATKEY_DHWBLOCKING PROGMEM;
extern PGM_P STR_STATKEY_ENABLE PROGMEM;
extern PGM_P STR_STATKEY_OPENBYPASS PROGMEM;
extern PGM_P STR_STATKEY_AUTOBYPASS PROGMEM;
extern PGM_P STR_STATKEY_FREEVENTENABLE PROGMEM;
extern PGM_P STR_STATKEY_LASTSETPOINTSRC PROGMEM;
extern PGM_P STR_STATKEY_BYPASS PROGMEM;
extern PGM_P STR_STATKEY_TXCOUNT PROGMEM;
extern PGM_P STR_STATKEY_RXCOUNT PROGMEM;
extern PGM_P STR_STATKEY_CONNECTED PROGMEM;
extern PGM_P STR_STATKEY_PIERROR PROGMEM;
extern PGM_P STR_STATKEY_RESETREASON PROGMEM;

extern PGM_P STR_STATKEY_FLAMESTATS PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_DUTY PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_FREQ PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_ONTIME PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_OFFTIME PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_CURRENTONTIME PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_CURRENTOFFTIME PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_LASTONTIME PROGMEM;
extern PGM_P STR_STATKEY_FLAMESTATS_LASTOFFTIME PROGMEM;
extern PGM_P STR_STATKEY_FLOWSET_TEMP PROGMEM;
extern PGM_P STR_STATKEY_COOLING PROGMEM;
extern PGM_P STR_STATKEY_FLOWSETPOINT PROGMEM;

extern class DevStatus {
friend class DevStatusLock;
private:
    SemaphoreHandle_t mutex;
    std::atomic<uint32_t> minLargestBlock{UINT32_MAX};
    std::atomic<uint32_t> minSampledFreeHeap{UINT32_MAX};
    std::atomic<uint32_t> minSampledDmaFreeHeap{UINT32_MAX};
    std::atomic<uint32_t> minSampledDmaLargestBlock{UINT32_MAX};
    std::atomic<uint32_t> loopStackMinFree{UINT32_MAX};
    std::atomic<uint32_t> asyncTcpStackMinFree{UINT32_MAX};
    std::atomic_flag statusInUse = ATOMIC_FLAG_INIT;
    std::atomic<uint32_t> statusHttpBusy{0};
    std::atomic<uint32_t> statusHttpMemoryBusy{0};
    std::atomic<uint32_t> statusHttpErrors{0};
public:
    DevStatus();
    bool lock();
    void unlock();
    void sampleMemory();
    void sampleLoopStack();
    void sampleAsyncTcpStack();
    void writeMemoryDiagnostics(JsonObject doc);
    bool tryAcquireStatus();
    void releaseStatus();
    void recordHttpStatusBusy();
    void recordHttpStatusMemoryBusy();
    void recordHttpStatusError();
    void buildDoc(JsonObject doc);
    bool sendDiscovery();
    uint32_t numWifiDiscon;
} devstatus;

class StatusGuard {
public:
    StatusGuard(): acquired(devstatus.tryAcquireStatus()) {}
    StatusGuard(const StatusGuard &) = delete;
    StatusGuard &operator=(const StatusGuard &) = delete;
    StatusGuard(StatusGuard &&other) noexcept: acquired(other.acquired) {
        other.acquired = false;
    }
    ~StatusGuard() {
        if (acquired)
            devstatus.releaseStatus();
    }
    explicit operator bool() const { return acquired; }
private:
    bool acquired;
};

#endif