#include "HADiscLocal.h"
#include "otvalues.h"
#include <WiFi.h>

OTThingHADiscovery haDisc;

const char *DEVNAME PROGMEM = "OTthing";
const char *MANUFACTURER PROGMEM = "Seegel Systeme";

static String getProductVersion(OTValue *value) {
    if (value == nullptr || !value->isSet())
        return "";

    const uint16_t rawVersion = value->getValue();
    String version(rawVersion >> 8);
    version += '.';
    version += String(rawVersion & 0xFF);
    return version;
}

OTThingHADiscovery::OTThingHADiscovery() {
    manufacturer = MANUFACTURER;
}

void OTThingHADiscovery::begin() {
    // set here, not in the ctor: static init order of devName is undefined
    devName = FPSTR(DEVNAME);

    String shortMac = WiFi.macAddress();
    shortMac.remove(0, 9);
    int idx;
    while ( (idx = shortMac.indexOf(':')) >= 0)
        shortMac.remove(idx, 1);
    devPrefix = F("otthing_");
    devPrefix += shortMac;
}

void OTThingHADiscovery::createSwitch(String name, Mqtt::MqttTopic topic) {
    HADiscovery::createSwitch(name, Mqtt::getTopicString(topic), mqtt.getCmdTopic(topic));
}

void OTThingHADiscovery::createNumber(String name, Mqtt::MqttTopic topic) {
    HADiscovery::createNumber(name, Mqtt::getTopicString(topic), mqtt.getCmdTopic(topic));
}

void OTThingHADiscovery::createClima(String name, Mqtt::MqttTopic topic) {
    HADiscovery::createClima(name, Mqtt::getTopicString(topic), mqtt.getCmdTopic(topic));
}

void OTThingHADiscovery::createTempSensor(String name, Mqtt::MqttTopic topic) {
    HADiscovery::createTempSensor(name, Mqtt::getTopicString(topic));
}

bool OTThingHADiscovery::publish(const bool avail) {
    if (!avail)
        haDisc.clearDoc();
    else {
         // Expose direct web configuration endpoint in HA device info using IP only.
        String cfgUrl = F("http://");
        cfgUrl += WiFi.localIP().toString();
        doc[F("dev")][F("cu")] = cfgUrl;
    }

    return mqtt.publish(topic, doc, true);
}

void OTThingHADiscovery::setSlaveAvailability() {
    setAvailability(mqtt.getStatusTopic(), F("{{ 'online' if (value | int(0) | bitwise_and(2)) != 0 else 'offline' }}"));

    String brand;
    OTValue *brandInfo = OTValue::getSlaveValue(OpenThermMessageID::Brand);
    if (brandInfo != nullptr && brandInfo->isSet())
        brand = static_cast<BrandInfo *>(brandInfo)->getBrand();

    setSubDevice(F("_slave"), F("OT slave"), brand,
                 getProductVersion(OTValue::getSlaveValue(OpenThermMessageID::SlaveVersion)));
}

void OTThingHADiscovery::setRoomunitAvailability() {
    setAvailability(mqtt.getStatusTopic(), F("{{ 'online' if (value | int(0) | bitwise_and(4)) != 0 else 'offline' }}"));
    setSubDevice(F("_roomunit"), F("OT roomunit"), "",
                 getProductVersion(OTValue::getroomUnitValue(OpenThermMessageID::MasterVersion)));
}

void OTThingHADiscovery::setOTThingAvailability() {
    setAvailability(mqtt.getStatusTopic(), F("{{ 'online' if (value | int(0) | bitwise_and(1)) != 0 else 'offline' }}"));
}

void OTThingHADiscovery::setBLEDevice(const String &address) {
    setSubDevice(String(F("_ble_")) + address, String(F("BLE sensor ")) + address, "", "");
}

void OTThingHADiscovery::setSubDevice(const String &idSuffix, const String &deviceName,
                                      const String &deviceManufacturer, const String &swVersion) {
    JsonObject dev = doc[F("dev")];
    dev[F("ids")][0] = devPrefix + idSuffix;
    dev[F("name")] = deviceName;
    dev.remove(F("mf"));
    dev.remove(F("sw"));
    if (!deviceManufacturer.isEmpty())
        dev[F("mf")] = deviceManufacturer;
    if (!swVersion.isEmpty())
        dev[F("sw")] = swVersion;
    dev[F("via_device")] = devPrefix;
}

bool OTThingHADiscovery::publish(const bool avail, const Mqtt::ValueTemplateType vt, PGM_P field, const uint8_t ch) {
    haDisc.setValueTemplate(mqtt.getValueTemplate(vt, field, ch));
    return haDisc.publish(avail);
}

HADiscovery::ClimateAction OTThingHADiscovery::calcAction(const bool active, const bool enabled, const HADiscovery::ClimateAction actAction) {
    if (active)
        return actAction;

    return enabled ? HADiscovery::ACTION_IDLE : HADiscovery::ACTION_OFF;
}