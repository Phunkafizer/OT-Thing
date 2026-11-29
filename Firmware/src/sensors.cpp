#include "sensors.h"
#include <DallasTemperature.h>
#include <WiFi.h>
#include "HADiscLocal.h"
#include "devstatus.h"
#include "main.h"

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
BLESensor* BLESensor::last = nullptr;
OneWireNode *OneWireNode::last = nullptr;
static OneWire oneWire;

class SensorLock: public SemHelper {
public:
    SensorLock(): SemHelper(AddressableSensor::mutex, 100) {    
    }
};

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

void Sensor::loopAll() {
    static uint32_t wifiConnectedMs = 0;
    NimBLEScan* pBLEScan = NimBLEDevice::getScan();
    if (!WiFi.isConnected() && !configMode) {
        wifiConnectedMs = millis();
        if (pBLEScan && pBLEScan->isScanning())
            pBLEScan->stop();
    }
    else if (pBLEScan && !pBLEScan->isScanning() && ((millis() - wifiConnectedMs) > 10000))
        pBLEScan->start(0, false, true);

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
    loop();
}

void OneWireNode::clear() {
    // free all nodes
    while (last) {
        auto node = static_cast<OneWireNode*>(last->next);
        delete static_cast<OneWireNode*>(last);
        last = node;
    }
}

void OneWireNode::loop() {
    static uint32_t next = 0;
    if (last == nullptr)
        return;
    if (millis() > next) {
        OneWireNode *node = last;
        DallasTemperature ds(&oneWire);
        ds.requestTemperatures();
        while (node) {
            node->temp = round10(ds.getTempC(node->adr));
            if (node->temp != DEVICE_DISCONNECTED_C) {
                std::vector<Sensor*> items = Sensor::findByOwn(node);
                for (auto item : items)
                    item->set(node->temp, Sensor::SOURCE_1WIRE);
            }
            node = static_cast<OneWireNode*>(node->next);
        }
        next = millis() + 5000;
    }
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


class scanCallbacks : public NimBLEScanCallbacks {
    void onResult(const NimBLEAdvertisedDevice* dev) override {
        BLESensor::onDiscovery(dev);
    }
} scanCallbacks;

BLESensor::BLESensor(const uint8_t *adr):
        AddressableSensor(adr, 6, (AddressableSensor**) &last) {
    temp = NAN;
}

bool BLESensor::getTemp(double &val) const {
    if (!tempValid)
        return false;
    if ((millis() - lastTempMillis) > TEMP_TIMEOUT_MS)
        return false;
    val = temp;
    return true;
}

void BLESensor::begin() {
    if (!NimBLEDevice::isInitialized())
        BLEDevice::init("");

    BLEDevice::setPower(9);
    NimBLEScan* pBLEScan = NimBLEDevice::getScan();
    pBLEScan->setScanCallbacks(&scanCallbacks, true);
    pBLEScan->setActiveScan(false);
    pBLEScan->setMaxResults(0);
    pBLEScan->setInterval(160);
    pBLEScan->setWindow(80);
}

void BLESensor::onDiscovery(const NimBLEAdvertisedDevice* dev) {
    auto srvdata = dev->getServiceData(NimBLEUUID("fcd2"));
    if (srvdata.length() == 0)
        return;

    if (srvdata[0] != 0x40)
        return;

    SensorLock lock;

    if (!lock)
        return;

    BLESensor *sensor = find(dev->getAddress().getVal());
    if (sensor == nullptr) {
        sensor = new BLESensor(dev->getAddress().getVal());
        sensor->sendDiscovery();
    }
    
    sensor->parse(srvdata);
    sensor->rssi = dev->getRSSI();
}

void BLESensor::parse(std::string &data) {
    int i = 1;
    while (i < data.length()) {
        switch (data[i++]) {
        case 0x00:
            // packet ID
            i++;
            break;

        case 0x01:
            this->bat = data[i++];
            this->batValid = true;
            break;

        case 0x02: {
            if (i + 1 >= data.length())
                return;
            // BTHome: sint16, little endian, 0.01 degC. Cast bytes to uint8_t,
            // std::string elements are char and may be signed.
            const int16_t raw = (int16_t) ((uint8_t) data[i] | ((uint8_t) data[i+1] << 8));
            const double t = round10(raw / 100.0); // 0.01 degC -> 0.1 degC
            i += 2;
            if ((t < -40.0) || (t > 85.0)) // implausible, ignore
                break;
            this->temp = t;
            this->tempValid = true;
            this->lastTempMillis = millis();
            break;
        }

        case 0x03: {
            if (i + 1 >= data.length())
                return;
            // BTHome: uint16, little endian, 0.01 %
            this->rh = ((uint8_t) data[i] | ((uint8_t) data[i+1] << 8)) / 100;
            this->rhValid = true;
            i += 2;
            break;
        }

        case 0x0C: {
            //uint16_t v = data[i] | (data[i+1] << 8);
            i += 2;
            break;
        }

        default:
            // BTHome objects carry no length prefix, so an unknown object id
            // cannot be skipped safely: stop parsing this advertisement.
            return;
        }
    }
}

BLESensor* BLESensor::find(const uint8_t *adr) {
    BLESensor *node = last;
    while (node) {
        if (memcmp(adr, node->adr, 6) == 0)
            return node;
        node = static_cast<BLESensor*>(node->next);
    }
    return nullptr;
}

void BLESensor::writeJsonAll(JsonObject &status) {
    AddressableSensor::writeJsonAll(status, last);
}

void BLESensor::writeJson(JsonVariant val) {
    JsonObject obj = val.to<JsonObject>();
    double t;
    if (getTemp(t))
        obj[F("temp")] = t;
    else
        obj[F("temp")] = nullptr;
    // rh/bat are only reported once the device actually sent them: BTHome
    // allows partial payloads, and a default of 0 would look like a dead
    // battery or bone-dry air in Home Assistant.
    if (rhValid)
        obj[F("rh")] = this->rh;
    else
        obj[F("rh")] = nullptr;
    if (batValid)
        obj[F("bat")] = this->bat;
    else
        obj[F("bat")] = nullptr;
    obj[F("rssi")] = this->rssi;
    if (tempValid)
        obj[F("age")] = (millis() - lastTempMillis) / 1000; // seconds since last temperature
}

bool BLESensor::sendDiscoveryAll() {
    return AddressableSensor::sendDiscoveryAll(last);
}

bool BLESensor::sendDiscovery() {
    bool result = true;

    String path1 = F("{{ value_json['BLE']['");
    path1 += getAdr();
    path1 += F("']['?'] }}");

    String id = F("ble_t_");
    id += getAdr();
    haDisc.createTempSensor(F("BLE temp"), id);
    String path = path1;
    path.replace("?", F("temp"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    // age is absent until the first valid temperature, so HA shows the
    // entity as unknown until data has arrived at least once.
    id = F("ble_age_");
    id += getAdr();
    haDisc.createSensor(F("BLE temp age"), id);
    haDisc.setDeviceClass(FPSTR(HA_DEVICE_CLASS_DURATION));
    haDisc.setUnit(F("s"));
    haDisc.setEntityCategory(HA_ENTITY_CATEGORY_DIAGNOSTIC);
    path = path1;
    path.replace("?", F("age"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_rh_");
    id += getAdr();
    haDisc.createSensor(F("BLE RH"), id);
    haDisc.setDeviceClass(F("humidity"));
    haDisc.setUnit(F("%"));
    path = path1;
    path.replace("?", F("rh"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_bat_");
    id += getAdr();
    haDisc.createSensor(F("BLE bat."), id);
    haDisc.setDeviceClass(F("battery"));
    haDisc.setUnit(F("%"));
    path = path1;
    path.replace("?", F("bat"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_rssi_");
    id += getAdr();
    haDisc.createSensor(F("BLE RSSI"), id);
    haDisc.setDeviceClass(F("signal_strength"));
    haDisc.setUnit(F("dBm"));
    path = path1;
    path.replace("?", F("rssi"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    return result;
}