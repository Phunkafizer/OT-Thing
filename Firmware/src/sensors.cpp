#include "sensors.h"
#include <DallasTemperature.h>
#include <WiFi.h>
#include "HADiscLocal.h"
#include "bthome.h"
#include "devstatus.h"
#include "main.h"
#include "heapdiagnostics.h"
#include <atomic>

Sensor roomTemp[2] = {
    Sensor(0.2),
    Sensor(0.2)
};
AutoSensor roomSetPoint[2];
OutsideTemp outsideTemp;
Sensor returnTemp[2] = {
    Sensor(0.4),
    Sensor(0.4)
};

SemaphoreHandle_t AddressableSensor::mutex;
Sensor* Sensor::lastSensor = nullptr;
uint32_t Sensor::lastSmooth = 0;
OneWireNode *OneWireNode::last = nullptr;
static OneWire oneWire;
static DallasTemperature oneWireTemperatures(&oneWire);
static constexpr uint32_t ONE_WIRE_INTERVAL_MS = 5000;
static const uint32_t ONE_WIRE_CONVERSION_MS = DallasTemperature::millisToWaitForConversion(12);
static bool oneWireConversionPending = false;
static uint32_t oneWireMeasurementTime = 0;
static std::atomic<bool> bleScanMemoryPaused{false};

Sensor::Sensor(const double alpha):
    src(SOURCE_NA),
    setFlag(false),
    alpha(alpha) {
    prevSensor = lastSensor;
    lastSensor = this;
}

void Sensor::set(const double val, const Source src, const Source lastSrc) {
    if ((src == this->src) || (src == SOURCE_NA)) {
        value = val;
        if ((!setFlag) || (alpha == 1.0))
            smoothed = val;
        setFlag = true;
        if (lastSrc != SOURCE_NA)
            lastSetSrc = lastSrc;
        else if (src != SOURCE_NA)
            lastSetSrc = src;
    }
}

void Sensor::updateSmooth() {
    smoothed = alpha * value + (1.0 - alpha) * smoothed;
}

bool Sensor::get(double &val, const bool raw) {
    if (src == SOURCE_BLE) {
        SensorLock lock;
        if (!lock)
            return false;

        auto *sensor = BLESensor::find(adr);
        double bleTemp;
        if ((sensor != nullptr) && sensor->getTemp(bleTemp))
            set(bleTemp, SOURCE_BLE);
        else
            setFlag = false; // no (recent) value: report unavailable instead of a stale/invalid one
    }

    if (setFlag) {
        if (raw)
            val = value;
        else
            val = smoothed;
        val = round10(val);
    }
    
    return setFlag;
}

void Sensor::writeJson(JsonVariant val) {
    double d;
    if (!get(d))
        val.set(nullptr);
    else {
        JsonObject obj = val.to<JsonObject>();
        obj[F("current")] = round10(smoothed);
        obj[F("raw")] = round10(value);
        obj[STR_STATKEY_LASTSETPOINTSRC] = lastSetSrc;
    }
}

Sensor::operator bool() const {
    return setFlag;
}

std::vector<Sensor*> Sensor::findByOwn(const OneWireNode *own) {
    std::vector<Sensor*> result;
    Sensor *item = lastSensor;
    while (item) {
        if (item->own == own)
            result.push_back(item);
        item = item->prevSensor;
    }
    return result;
}

void Sensor::setConfig(JsonObject &obj) {
    auto newSrc = (Source) (obj["source"] | (int) SOURCE_NA);
    if (src != newSrc) {
        setFlag = false;
        src = newSrc;
    }
    
    own = nullptr;
    switch (src) {
    case SOURCE_1WIRE:
        own = OneWireNode::find(String(obj["adr"]));
        setFlag = false;
        break;

    case SOURCE_BLE:
        for (int i=0; i<6; i++)
            adr[i] = strtol(String(obj[F("adr")]).substring(i * 2, i * 2 + 2).c_str(), 0, 16);
        break;

    default:
        break;
    }
}

bool Sensor::isMqttSource() {
    return (src == SOURCE_MQTT) || (src == SOURCE_AUTO);
}

bool Sensor::isOtSource() {
    return (src == SOURCE_OT);
}

bool Sensor::isBleScanMemoryPaused() {
    return bleScanMemoryPaused.load(std::memory_order_relaxed);
}

void Sensor::loopAll() {
    static uint32_t wifiConnectedMs = 0;
    static uint32_t lastMemoryCheck = 0;
    static MemoryPolicy::BleScanGuard scanGuard;
    static bool stopFailedLogged = false;
    static bool startFailedLogged = false;
    const uint32_t now = millis();
    if (uint32_t(now - lastMemoryCheck) >= 250) {
        lastMemoryCheck = now;
        bleScanMemoryPaused.store(scanGuard.update(HeapDiagnostics::snapshot(), now),
                                  std::memory_order_relaxed);
    }
    NimBLEScan* pBLEScan = NimBLEDevice::getScan();
    if (!WiFi.isConnected() && !configMode) {
        wifiConnectedMs = now;
    }
    const bool mayScan = (WiFi.isConnected() || configMode) &&
                         uint32_t(now - wifiConnectedMs) > 10000 &&
                         !isBleScanMemoryPaused();
    if (pBLEScan && !mayScan && pBLEScan->isScanning()) {
        if (!pBLEScan->stop()) {
            if (!stopFailedLogged)
                log_e("BLE scan stop failed");
            stopFailedLogged = true;
        } else {
            stopFailedLogged = false;
        }
    } else if (pBLEScan && mayScan && !pBLEScan->isScanning()) {
        if (!pBLEScan->start(0, false, true)) {
            if (!startFailedLogged)
                log_e("BLE scan start failed");
            startFailedLogged = true;
        } else {
            startFailedLogged = false;
        }
    }

    const bool smooth = ((millis() - lastSmooth) >= 60000);
    if (smooth)
        lastSmooth = millis();
    
    Sensor *item = lastSensor;
    while (item) {
        item->loop();
        if (smooth && item->setFlag)
            item->updateSmooth();
        item = item->prevSensor;
    }
}

AutoSensor::AutoSensor():
    Sensor(1.0) {
    memset(values, 0, sizeof(values));
}

void AutoSensor::set(const double val, const Source src, const Source lastSrc, const bool forceChange) {
    if ((this->src == SOURCE_AUTO) && (src != SOURCE_NA)) {
        if ((val != values[src]) || forceChange) {
            Source tmp = lastSrc;
            if (tmp == SOURCE_NA)
                tmp = src;
            Sensor::set(val, SOURCE_AUTO, tmp);
            values[src] = val;
        }
    }
    else
        Sensor::set(val, src, lastSrc);
}

void AutoSensor::set(const double val, const Source src, const Source lastSrc) {
    if ((this->src == SOURCE_AUTO) && (src != SOURCE_NA)) {
        if (src == SOURCE_OT && setFlag && isNotOtSourced()) {
            double overrideTemp;
            if (get(overrideTemp) &&
                temperatureToOtData(overrideTemp) == temperatureToOtData(val)) {
                // Cache the override echo without handing control back to the room unit.
                values[src] = val;
                return;
            }
        }
        if (val != values[src]) {
            Source tmp = lastSrc;
            if (tmp == SOURCE_NA)
                tmp = src;
            Sensor::set(val, SOURCE_AUTO, tmp);
            values[src] = val;
        }
    }
    else
        Sensor::set(val, src, lastSrc);
}

bool AutoSensor::isNotOtSourced() const {
    return (lastSetSrc != SOURCE_OT) && (lastSetSrc != SOURCE_NA);
}

OutsideTemp::OutsideTemp():
        Sensor(0.2),
        nextMillis(0),
        httpState(HTTP_IDLE) {

    acli.onData([this](void *arg, AsyncClient *client, void *data, size_t len) {
        replyBuf += String((char*) data, len);
    });

    acli.onDisconnect([](void *arg, AsyncClient *client) {
        client->close();
    });

    acli.onError([](void *arg, AsyncClient *client, int8_t error) {
        client->close();
    });
}

void OutsideTemp::setConfig(JsonObject &obj) {
    const Source prevSrc = src;
    Sensor::setConfig(obj);
    if (src != prevSrc)
        lastHistPos = -1;
    lat = obj[F("lat")];
    lon = obj[F("lon")];
    apikey = obj[F("apikey")].as<String>();
    interval = (uint16_t) obj[F("interval")] * 1000;
    if (interval == 0)
        interval = 30000;
    owResult.clear();
    nextMillis = 0;
}

void OutsideTemp::set(const double val, const Source src, const Source lastSrc) {
    if ((src != this->src) && (src != SOURCE_NA))
        return;

    Sensor::set(val, src, lastSrc);

    struct tm timeinfo;
    if (!getLocalTime(&timeinfo, 0))
        return;

    const int currentHour = timeinfo.tm_hour;
    if (lastHistPos < 0) {
        // first call ever: seed all hourly slots so avg is not skewed by zeros
        for (int i=0; i<sizeof(minValues)/sizeof(minValues[0]); i++)
            minValues[i] = maxValues[i] = val;
    }
    else if (currentHour != lastHistPos)
        minValues[currentHour] = maxValues[currentHour] = val;

    lastHistPos = currentHour;
    if (val < minValues[currentHour])
        minValues[currentHour] = val;
    if (val > maxValues[currentHour])
        maxValues[currentHour] = val;
}

void OutsideTemp::writeJson(JsonVariant val) {
    Sensor::writeJson(val);
    if (!setFlag)
        return;

    JsonObject obj = val.as<JsonObject>();
    double minVal = value, maxVal = value;
    if (lastHistPos >= 0) {
        for (int i=0; i<sizeof(minValues)/sizeof(minValues[0]); i++) {
            if (minValues[i] < minVal)
                minVal = minValues[i];
            if (maxValues[i] > maxVal)
                maxVal = maxValues[i];
        }
    }
    obj[F("min")] = minVal;
    obj[F("max")] = maxVal;
    obj[F("avg")] = round10(getAvg());
}

double OutsideTemp::getAvg() const {
    if (lastHistPos < 0)
        return setFlag ? value : 0.0;

    double avgVal = 0;
    for (int i=0; i<sizeof(minValues)/sizeof(minValues[0]); i++) {
        avgVal += (minValues[i] + maxValues[i]) / 2.0;
    }
    return avgVal / (sizeof(minValues)/sizeof(minValues[0]));
}

void OutsideTemp::loop() {
    if (src != SOURCE_OPENWEATHER)
        return;

    switch (httpState) {
    case HTTP_IDLE:
        if (millis() > nextMillis) {
            acli.connect("api.openweathermap.org", 80);
            httpState = HTTP_CONNECTING;
            nextMillis = millis() + 5000;
        }
        break;
    
    case HTTP_CONNECTING:
        if (acli.connected()) {
            // send HTTP GET
            httpState = HTTP_RECEIVING;
            String cmd = "GET /data/2.5/weather/?units=metric";
            cmd += "&lat=" + String(lat);
            cmd += "&lon=" + String(lon);
            cmd += "&appid=" + apikey + "\r\n\r\n";
            replyBuf.clear();
            acli.write(cmd.c_str());
            nextMillis = millis() + 5000;
        }
        else {
            if (millis() > nextMillis) {
                nextMillis = millis() + interval;
                acli.close();
                httpState = HTTP_IDLE;
            }
        }
        break;

    case HTTP_RECEIVING: {
        if (millis() > nextMillis)
            acli.close();

        if (!acli.connected()) {
            JsonDocument doc;
            owResult.clear();
            
            if (deserializeJson(doc, replyBuf) == DeserializationError::Ok) {
                if (doc[F("main")][F("temp")].is<JsonFloat>()) {
                    set(doc[F("main")][F("temp")].as<double>(), SOURCE_OPENWEATHER);
                    owResult = F("Ok");
                }
                else
                    setFlag = false;
            }
            if (owResult.isEmpty())
                owResult = replyBuf;
            replyBuf.clear();

            nextMillis = millis() + interval;
            httpState = HTTP_IDLE;
        }
        break;
    }
    default:
        break;
    }
}


AddressableSensor::AddressableSensor(const uint8_t *adr, const uint8_t adrLen, AddressableSensor **prev):
        next(*prev) {

    *prev = this;
    this->adrLen = adrLen;
    memcpy(this->adr, adr, adrLen);
}

void AddressableSensor::begin() {
    mutex = xSemaphoreCreateMutex();
}

String AddressableSensor::getAdr() const {
    String result;
    for (uint8_t i=0; i<adrLen; i++) {
        if (adr[i] < 0x10)
            result += '0';
        result += String(adr[i], 16);
    }
    return result;
}

AddressableSensor* AddressableSensor::find(String adr, AddressableSensor *last) {
    AddressableSensor *node = last;
    while (node) {
        if (node->getAdr() == adr)
            break;
        node = node->next;
    }
    return node;
}

void AddressableSensor::writeJsonAll(JsonObject &status, AddressableSensor *last) {
    SensorLock lock;
    if (!lock)
        return;

    AddressableSensor *node = last;
    while (node) {
        String adrStr = node->getAdr();
        JsonVariant var = status[adrStr].to<JsonVariant>();
        node->writeJson(var);            
        node = node->next;
    }
}

bool AddressableSensor::sendDiscoveryAll(AddressableSensor *last) {
    SensorLock lock;
    if (!lock)
        return false;

    bool result = true;
    
    AddressableSensor *node = last;
    while (node) {
        result &= node->sendDiscovery();  
        node = node->next;
    }
    return result;
}


OneWireNode::OneWireNode(uint8_t *addr):
        AddressableSensor(addr, 8, (AddressableSensor**) &last) {
    temp = DEVICE_DISCONNECTED_C;
}

void OneWireNode::begin(const uint8_t gpio) {
    oneWire.begin(gpio);
    oneWire.reset_search();

    uint8_t addr[8];
    while (oneWire.search(addr))
        new OneWireNode(addr);

    if (last != nullptr) {
        oneWireTemperatures.setOneWire(&oneWire);
        oneWireTemperatures.begin();
        oneWireTemperatures.setWaitForConversion(false);
        oneWireMeasurementTime = oneWireTemperatures.requestTemperatures().timestamp;
        oneWireConversionPending = true;
    }
}

void OneWireNode::clear() {
    if (oneWireConversionPending)
        oneWire.depower();
    oneWireConversionPending = false;
    oneWireMeasurementTime = 0;

    // free all nodes
    while (last) {
        auto node = static_cast<OneWireNode*>(last->next);
        delete static_cast<OneWireNode*>(last);
        last = node;
    }
}

void OneWireNode::loop() {
    if (last == nullptr)
        return;

    const uint32_t now = millis();
    if (!oneWireConversionPending) {
        if (uint32_t(now - oneWireMeasurementTime) >= ONE_WIRE_INTERVAL_MS) {
            oneWireMeasurementTime = oneWireTemperatures.requestTemperatures().timestamp;
            oneWireConversionPending = true;
        }
        return;
    }

    // Leave the bus untouched during conversion, including for parasite-powered sensors.
    if (uint32_t(now - oneWireMeasurementTime) < ONE_WIRE_CONVERSION_MS)
        return;

    OneWireNode *node = last;
    while (node) {
        node->temp = round10(oneWireTemperatures.getTempC(node->adr));
        if (node->temp != DEVICE_DISCONNECTED_C) {
            std::vector<Sensor*> items = Sensor::findByOwn(node);
            for (auto item : items)
                item->set(node->temp, Sensor::SOURCE_1WIRE);
        }
        node = static_cast<OneWireNode*>(node->next);
    }
    oneWireConversionPending = false;
    oneWireMeasurementTime = millis();
}

void OneWireNode::writeJson(JsonVariant val) {
    if (this->temp != DEVICE_DISCONNECTED_C)
        val.set(this->temp);
    else
        val.set(nullptr);
}

OneWireNode *OneWireNode::find(String adr) {
    return static_cast<OneWireNode*>(AddressableSensor::find(adr, last));
}

bool OneWireNode::sendDiscoveryAll() {
    return AddressableSensor::sendDiscoveryAll(last);
}

bool OneWireNode::sendDiscovery() {
    String id = F("1w_");
    id += getAdr();
    String name = F("1wire ");
    name += getAdr();
    haDisc.createTempSensor(name, id);
    String path = F("{{ value_json['1wire']['");
    path += getAdr();
    path += F("'] }}");
    haDisc.setValueTemplate(path);
    return haDisc.publish();
}

void OneWireNode::writeJsonAll(JsonObject &status) {
    AddressableSensor::writeJsonAll(status, last);
}
