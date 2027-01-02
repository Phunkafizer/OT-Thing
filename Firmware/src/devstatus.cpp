#include "devstatus.h"
#include <WiFi.h>
#include <rom/rtc.h>
#include "mqtt.h"
#include "portal.h"
#include "otcontrol.h"
#include "sensors.h"
#include "bthome.h"
#include "auxInput.h"
#include "heapdiagnostics.h"
#include <NimBLEDevice.h>

PGM_P STR_STATKEY_MASTER PROGMEM = "master";
PGM_P STR_STATKEY_SLAVE PROGMEM = "slave";
PGM_P STR_STATKEY_ROOMUNIT PROGMEM = "roomunit";
PGM_P STR_STATKEY_ROOMCOMPINTEGRATOR PROGMEM = "roomcompInteg";
PGM_P STR_STATKEY_ROOMTEMP PROGMEM = "roomtemp";
PGM_P STR_STATKEY_ROOMSETPOINT PROGMEM = "roomsetpoint";
PGM_P STR_STATKEY_CTRLMODE PROGMEM = "ctrlMode";
PGM_P STR_STATKEY_FLOWMIN PROGMEM = "flowMin";
PGM_P STR_STATKEY_OVERRIDE_TEMP PROGMEM = "ovrdTemp";
PGM_P STR_STATKEY_FLOWOFFSET PROGMEM = "flowOffset";
PGM_P STR_STATKEY_OVERRIDE_ON PROGMEM = "ovrdOn";
PGM_P STR_STATKEY_OVERRIDE PROGMEM = "ovrd";
PGM_P STR_STATKEY_ACTION PROGMEM = "action";
PGM_P STR_STATKEY_DHW PROGMEM = "dhw";
PGM_P STR_STATKEY_VENT PROGMEM = "vent";
PGM_P STR_STATKEY_RETURNLIMITINTEGRATOR PROGMEM = "retLimitInteg";
PGM_P STR_STATKEY_ROOMACTION PROGMEM = "roomAction";
PGM_P STR_STATKEY_ROOMMODE PROGMEM = "roomMode";
PGM_P STR_STATKEY_SUSPENDED PROGMEM = "suspended";
PGM_P STR_STATKEY_SUMMERMODE PROGMEM = "summerMode";
PGM_P STR_STATKEY_DHWBLOCKING PROGMEM = "dhwBlocking";
PGM_P STR_STATKEY_SETPOINT PROGMEM = "setpoint";
PGM_P STR_STATKEY_COOLING PROGMEM = "cooling";
PGM_P STR_STATKEY_FLOWSETPOINT PROGMEM = "flowsetpoint";
PGM_P STR_STATKEY_ENABLE PROGMEM = "enable";
PGM_P STR_STATKEY_OPENBYPASS PROGMEM = "openBypass";
PGM_P STR_STATKEY_AUTOBYPASS PROGMEM = "autoBypass";
PGM_P STR_STATKEY_FREEVENTENABLE PROGMEM = "freeVentEnable";
PGM_P STR_STATKEY_LASTSETPOINTSRC PROGMEM = "lastSetpointSrc";
PGM_P STR_STATKEY_BYPASS PROGMEM = "bypass";
PGM_P STR_STATKEY_TXCOUNT PROGMEM = "txCount";
PGM_P STR_STATKEY_RXCOUNT PROGMEM = "rxCount";
PGM_P STR_STATKEY_CONNECTED PROGMEM = "connected";
PGM_P STR_STATKEY_PIERROR PROGMEM = "piError";
PGM_P STR_STATKEY_RESETREASON PROGMEM = "resetReason";

PGM_P STR_STATKEY_FLAMESTATS PROGMEM = "flameStats";
PGM_P STR_STATKEY_FLAMESTATS_DUTY PROGMEM = "duty";
PGM_P STR_STATKEY_FLAMESTATS_FREQ PROGMEM = "freq";
PGM_P STR_STATKEY_FLAMESTATS_ONTIME PROGMEM = "onTime";
PGM_P STR_STATKEY_FLAMESTATS_OFFTIME PROGMEM = "offTime";
PGM_P STR_STATKEY_FLAMESTATS_CURRENTONTIME PROGMEM = "currentOnTime";
PGM_P STR_STATKEY_FLAMESTATS_LASTONTIME PROGMEM = "lastOnTime";
PGM_P STR_STATKEY_FLAMESTATS_CURRENTOFFTIME PROGMEM = "currentOffTime";
PGM_P STR_STATKEY_FLAMESTATS_LASTOFFTIME PROGMEM = "lastOffTime";

DevStatus devstatus;

class DevStatusLock: public SemHelper {
public:
    DevStatusLock(): SemHelper(devstatus.mutex, 100) {
    }
};

DevStatus::DevStatus():
        numWifiDiscon(0) {
    mutex = xSemaphoreCreateMutex();
}

bool DevStatus::lock() {
    const auto res = xSemaphoreTake(mutex, (TickType_t) 500 / portTICK_PERIOD_MS);
    return (res == pdTRUE);
}

void DevStatus::unlock() {
    xSemaphoreGive(mutex);
}

static void updateMinimum(std::atomic<uint32_t> &minimum, uint32_t value) {
    uint32_t previous = minimum.load(std::memory_order_relaxed);
    while (value < previous && !minimum.compare_exchange_weak(previous, value, std::memory_order_relaxed)) {
    }
}

void DevStatus::sampleMemory() {
    updateMinimum(minSampledFreeHeap, heap_caps_get_free_size(MALLOC_CAP_8BIT));
    updateMinimum(minLargestBlock, heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
    constexpr uint32_t dmaCaps = MALLOC_CAP_8BIT | MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    updateMinimum(minSampledDmaFreeHeap, heap_caps_get_free_size(dmaCaps));
    updateMinimum(minSampledDmaLargestBlock, heap_caps_get_largest_free_block(dmaCaps));
}

void DevStatus::sampleLoopStack() {
    updateMinimum(loopStackMinFree, uxTaskGetStackHighWaterMark(nullptr));
}

void DevStatus::sampleAsyncTcpStack() {
    updateMinimum(asyncTcpStackMinFree, uxTaskGetStackHighWaterMark(nullptr));
}

bool DevStatus::tryAcquireStatus() {
    return !statusInUse.test_and_set(std::memory_order_acquire);
}

void DevStatus::releaseStatus() {
    statusInUse.clear(std::memory_order_release);
}

void DevStatus::recordHttpStatusBusy() {
    statusHttpBusy.fetch_add(1, std::memory_order_relaxed);
}

void DevStatus::recordHttpStatusMemoryBusy() {
    statusHttpMemoryBusy.fetch_add(1, std::memory_order_relaxed);
}

void DevStatus::recordHttpStatusError() {
    statusHttpErrors.fetch_add(1, std::memory_order_relaxed);
}

void DevStatus::writeMemoryDiagnostics(JsonObject doc) {
    doc[F("minFreeHeap")] = ESP.getMinFreeHeap();
    const uint32_t sampledHeap = minSampledFreeHeap.load(std::memory_order_relaxed);
    if (sampledHeap != UINT32_MAX)
        doc[F("minSampledFreeHeap")] = sampledHeap;
    const uint32_t dmaFree = minSampledDmaFreeHeap.load(std::memory_order_relaxed);
    const uint32_t dmaBlock = minSampledDmaLargestBlock.load(std::memory_order_relaxed);
    if (dmaFree != UINT32_MAX)
        doc[F("minSampledDmaFreeHeap")] = dmaFree;
    if (dmaBlock != UINT32_MAX)
        doc[F("minSampledDmaLargestBlock")] = dmaBlock;
    doc[F("heapAllocFailures")] = HeapDiagnostics::failureCount();
    HeapDiagnostics::Failure failure;
    if (HeapDiagnostics::firstFailure(failure)) {
        JsonObject first = doc[F("heapFirstFailure")].to<JsonObject>();
        first[F("size")] = failure.size;
        first[F("caps")] = failure.capabilities;
        first[F("task")] = failure.task;
    }
    doc[F("statusHttpBusy")] = statusHttpBusy.load(std::memory_order_relaxed);
    doc[F("statusHttpMemoryBusy")] = statusHttpMemoryBusy.load(std::memory_order_relaxed);
    doc[F("statusHttpErrors")] = statusHttpErrors.load(std::memory_order_relaxed);
    doc[F("webSocketLogsDropped")] = portal.getDroppedWebSocketMessages();
    doc[F("webSocketHandshakesRejected")] = portal.getRejectedWebSocketHandshakes();
    doc[F("bleScanMemoryPauseRequested")] = Sensor::isBleScanMemoryPaused();
    const uint32_t block = minLargestBlock.load(std::memory_order_relaxed);
    const uint32_t loopStack = loopStackMinFree.load(std::memory_order_relaxed);
    const uint32_t asyncStack = asyncTcpStackMinFree.load(std::memory_order_relaxed);
    if (block != UINT32_MAX)
        doc[F("minLargestBlock")] = block;
    if (loopStack != UINT32_MAX)
        doc[F("loopStackMinFree")] = loopStack;
    if (asyncStack != UINT32_MAX)
        doc[F("asyncTcpStackMinFree")] = asyncStack;
}

 void DevStatus::buildDoc(JsonObject doc) {
    doc[F("runtime")] = millis() / 1000UL;
    doc[F("freeHeap")] = ESP.getFreeHeap();
    doc[F("largestBlock")] = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
    doc[F(STR_STATKEY_RESETREASON)] = (int) esp_reset_reason();
    doc[F("fw_version")] = F(BUILD_VERSION);
    doc[F("USB_connected")] = Serial.isConnected();
    doc[F("numWifiDisc")] = numWifiDiscon;

    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 0)) {
        char buffer[64];
        strftime(buffer, sizeof(buffer), "%d.%m.%Y %H:%M:%S", &timeinfo);
        doc[F("dateTime")] = buffer;
    }

    JsonObject jwifi = doc[F("wifi")].to<JsonObject>();
    jwifi[F("status")] =  WiFi.status();
    jwifi[F("mode")] = WiFi.getMode();
    jwifi[F("ipsta")] = WiFi.localIP().toString();
    jwifi[F("mac")] = WiFi.macAddress();
    jwifi[F("hostname")] = WiFi.getHostname();
    jwifi[F("sta_ssid")] = WiFi.SSID();
    jwifi[F("rssi")] = WiFi.RSSI();
    
    JsonObject jmqtt = doc[F("mqtt")].to<JsonObject>();
    jmqtt[F("connected")] = mqtt.connected();
    jmqtt[F("basetopic")] = mqtt.getBaseTopic();
    jmqtt[F("numDisc")] = mqtt.getNumDisc();
    jmqtt[F("statusSkipped")] = mqtt.getStatusSkipped();
    jmqtt[F("statusMemorySkipped")] = mqtt.getStatusMemorySkipped();
    jmqtt[F("statusBackpressureSkipped")] = mqtt.getStatusBackpressureSkipped();
    jmqtt[F("statusErrors")] = mqtt.getStatusErrors();
    jmqtt[F("statusSerializeErrors")] = mqtt.getStatusSerializeErrors();
    jmqtt[F("statusPayloadBytes")] = mqtt.getStatusPayloadBytes();
    jmqtt[F("statusPublishBlock")] = mqtt.getStatusPublishBlock();

    otcontrol.getJson(doc);

    outsideTemp.writeJson(doc[F("outsideTemp")].to<JsonVariant>());

    if (!outsideTemp.owResult.isEmpty())
        doc[F("owResult")] = outsideTemp.owResult;

    JsonObject jo = doc[F("1wire")].to<JsonObject>();
    OneWireNode::writeJsonAll(jo);

    JsonObject ble = doc[F("BLE")].to<JsonObject>();
    BLESensor::writeJsonAll(ble);

    for (int i=0; i<sizeof(auxInput) / sizeof(auxInput[0]); i++)
        auxInput[i].getJson(doc);

    sampleMemory();
    writeMemoryDiagnostics(doc);
}

bool DevStatus::sendDiscovery() {
    bool discFlag = true;

    haDisc.createSensor(F("reset reason"), F("reset_reason"));
    haDisc.setEntityCategory(HA_ENTITY_CATEGORY_DIAGNOSTIC);
    haDisc.setOTThingAvailability();
    discFlag &= haDisc.publish(true, Mqtt::VALTMPL_ROOT, STR_STATKEY_RESETREASON);

    static const struct {
        const char *name;
        const char *id;
        const char *field;
    } memorySensors[] = {
        {"minimum free heap", "min_free_heap", "minFreeHeap"},
        {"minimum largest free block", "min_largest_block", "minLargestBlock"},
        {"loop minimum free stack", "loop_stack_min_free", "loopStackMinFree"},
        {"async TCP minimum free stack", "async_tcp_stack_min_free", "asyncTcpStackMinFree"},
    };
    for (const auto &sensor : memorySensors) {
        haDisc.createSensor(sensor.name, sensor.id);
        haDisc.setUnit(F("B"));
        haDisc.setEntityCategory(HA_ENTITY_CATEGORY_DIAGNOSTIC);
        haDisc.setOTThingAvailability();
        discFlag &= haDisc.publish(true, Mqtt::VALTMPL_ROOT, sensor.field);
    }

    return discFlag;
}
