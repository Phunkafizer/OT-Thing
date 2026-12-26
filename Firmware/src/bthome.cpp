#include "bthome.h"
#include "HADiscLocal.h"

BLESensor* BLESensor::last = nullptr;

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
        const uint8_t dt = (uint8_t) data[i++];
        if (i >= data.length())
            break;

        switch (dt) {
        case 0x00:
            // packet ID
            i++;
            break;

        case 0x01: // battery
            this->bat = data[i++];
            this->batValid = true;
            break;

        case 0x02: { // temperature sint16 0.01 °C
            if (i + 1 >= data.length())
                return;
            const int16_t raw = (int16_t) ((uint8_t) data[i] | ((uint8_t) data[i+1] << 8));
            const double t = round10(raw / 100.0); // 0.01 degC -> 0.1 degC
            setTemp(t);
            i += 2;
            break;
        }

        case 0x03: // humidity 0.01 %
            if (i + 1 >= data.length())
                return;
            // BTHome: uint16, little endian, 0.01 %
            this->rh = round(((uint8_t) data[i] | ((uint8_t) data[i+1] << 8)) / 100);
            this->rhValid = true;
            i += 2;
            break;

        case 0x2E: //humidity uint8_t 1 %
            this->rh = (uint8_t) data[i++];
            this->rhValid = true;
            break;

        case 0x45: { // temperature sint16 0.1 °C
            if (i + 1 >= data.length())
                return;
            const int16_t raw = (int16_t) ((uint8_t) data[i] | ((uint8_t) data[i+1] << 8));
            const double t = raw / 10.0; // 0.1 degC -> 0.1 degC
            setTemp(t);
            i += 2;
            break;
        }
        
        case 0x0C: // voltage uint16_t mV
            i += 2;
            break;

        case 0x1E: // 
        case 0x64: //
            i++;
            break;

        default:
            // BTHome objects carry no length prefix, so an unknown object id
            // cannot be skipped safely: stop parsing this advertisement.
            return;
        }
    }
}

void BLESensor::setTemp(const double t) {
    if ((t >= -40.0) && (t <= 85.0)) { // plausible?
        this->temp = t;
        this->tempValid = true;
        this->lastTempMillis = millis();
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
    if (!mqtt.isBLEDiscoveryEnabled())
        return true;

    bool result = true;
    const String address = getAdr();

    String path1 = F("{{ value_json['BLE']['");
    path1 += address;
    path1 += F("']['?'] }}");

    String id = F("ble_t_");
    id += address;
    haDisc.createTempSensor(F("BLE temp"), id);
    haDisc.setBLEDevice(address);
    String path = path1;
    path.replace("?", F("temp"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    // age is absent until the first valid temperature, so HA shows the
    // entity as unknown until data has arrived at least once.
    id = F("ble_age_");
    id += address;
    haDisc.createSensor(F("BLE temp age"), id);
    haDisc.setBLEDevice(address);
    haDisc.setDeviceClass(FPSTR(HA_DEVICE_CLASS_DURATION));
    haDisc.setUnit(F("s"));
    haDisc.setEntityCategory(HA_ENTITY_CATEGORY_DIAGNOSTIC);
    path = path1;
    path.replace("?", F("age"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_rh_");
    id += address;
    haDisc.createSensor(F("BLE RH"), id);
    haDisc.setBLEDevice(address);
    haDisc.setDeviceClass(F("humidity"));
    haDisc.setUnit(F("%"));
    path = path1;
    path.replace("?", F("rh"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_bat_");
    id += address;
    haDisc.createSensor(F("BLE bat."), id);
    haDisc.setBLEDevice(address);
    haDisc.setDeviceClass(F("battery"));
    haDisc.setUnit(F("%"));
    path = path1;
    path.replace("?", F("bat"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    id = F("ble_rssi_");
    id += address;
    haDisc.createSensor(F("BLE RSSI"), id);
    haDisc.setBLEDevice(address);
    haDisc.setDeviceClass(F("signal_strength"));
    haDisc.setUnit(F("dBm"));
    path = path1;
    path.replace("?", F("rssi"));
    haDisc.setValueTemplate(path);
    result &= haDisc.publish();

    return result;
}
