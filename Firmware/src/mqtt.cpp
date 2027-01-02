#include "mqtt.h"
#include <WiFi.h>
#include <devstatus.h>
#include "portal.h"
#include "sensors.h"
#include "bthome.h"
#include "auxInput.h"
#include "otcontrol.h"
#include "util.h"
#include "heapdiagnostics.h"
#include "mqttschedule.h"

static struct {
    Mqtt::MqttTopic topic;
    const char *str;
} topicList[] PROGMEM = {
    {Mqtt::TOPIC_OUTSIDETEMP, "outsideTemp"},
    {Mqtt::TOPIC_DHWSETTEMP, "dhwSetTemp"},
    {Mqtt::TOPIC_CHSETTEMP1, "chSetTemp1"},
    {Mqtt::TOPIC_CHSETTEMP2, "chSetTemp2"},
    {Mqtt::TOPIC_CHMINTEMP1, "chMinTemp1"},
    {Mqtt::TOPIC_CHMINTEMP2, "chMinTemp2"},
    {Mqtt::TOPIC_DHWMODE, "dhwMode"},
    {Mqtt::TOPIC_CHMODE1, "chMode1"},
    {Mqtt::TOPIC_CHMODE2, "chMode2"},
    {Mqtt::TOPIC_ROOMTEMP1, "roomTemp1"},
    {Mqtt::TOPIC_ROOMTEMP2, "roomTemp2"},
    {Mqtt::TOPIC_ROOMMODE1, "roomMode1"},
    {Mqtt::TOPIC_ROOMMODE2, "roomMode2"},
    {Mqtt::TOPIC_ROOMSETPOINT1, "roomSetpoint1"},
    {Mqtt::TOPIC_ROOMSETPOINT2, "roomSetpoint2"},
    {Mqtt::TOPIC_OVERRIDECHFLOW1, "overrideChFlow1"},
    {Mqtt::TOPIC_OVERRIDECHFLOW2, "overrideChFlow2"},
    {Mqtt::TOPIC_OVERRIDECHON1, "overrideChOn1"},
    {Mqtt::TOPIC_OVERRIDECHON2, "overrideChOn2"},
    {Mqtt::TOPIC_VENTSETPOINT, "ventSetpoint"},
    {Mqtt::TOPIC_VENTENABLE, "ventEnable"},
    {Mqtt::TOPIC_OPENBYPASS, "openBypass"},
    {Mqtt::TOPIC_AUTOBYPASS, "autoBypass"},
    {Mqtt::TOPIC_FREEVENTENABLE, "freeVentEnable"},
    {Mqtt::TOPIC_MAXMODULATION, "maxModulation"},
    {Mqtt::TOPIC_BYPASS, "bypass"},
    {Mqtt::TOPIC_SUMMERMODE, "summerMode"},
    {Mqtt::TOPIC_DHWBLOCKING, "dhwBlocking"},
    {Mqtt::TOPIC_COOLINGMODE, "coolingMode"},
    {Mqtt::TOPIC_COOLINGCTRL, "coolingCtrl"},
    {Mqtt::TOPIC_TURBOSHIFT1, "turboShift1"},
    {Mqtt::TOPIC_TURBOSHIFT2, "turboShift2"},
    {Mqtt::TOPIC_TURBODURATION1, "turboDuration1"},
    {Mqtt::TOPIC_TURBODURATION2, "turboDuration2"},
    {Mqtt::TOPIC_FLOW_OFFSET1, "flowOffset1"},
    {Mqtt::TOPIC_FLOW_OFFSET2, "flowOffset2"},
};

Mqtt mqtt;
static uint32_t numDisc = 0;
static WiFiClient espClient;
static String mqttRxTopic;
static String mqttRxPayload;
static bool mqttRxRetain;
static constexpr size_t MQTT_QUEUE_LIMIT_BYTES = 8192;

void mqttConnectCb(bool sessionPresent) {
    mqtt.onConnect();
    devstatus.sampleAsyncTcpStack();
}

void mqttDisconnectCb(AsyncMqttClientDisconnectReason reason) {
    mqtt.onDisconnect(reason);
}

static void mqttMessageReceived(char* topic, char* payload, AsyncMqttClientMessageProperties properties, size_t len, size_t index, size_t total) {
    // AsyncMqttClient may deliver one MQTT message in multiple chunks.
    if ( (mqttRxTopic != String(topic)) || (index == 0) ) {
        mqttRxTopic = String(topic);
        mqttRxPayload = "";
        mqttRxPayload.reserve(total);
        mqttRxRetain = properties.retain;
    }

    mqttRxPayload.concat(payload, len);

    if ((index + len) >= total) {
        mqtt.onMessage(topic, mqttRxPayload, mqttRxRetain);
        mqttRxTopic = "";
        mqttRxPayload = "";
    }
    devstatus.sampleAsyncTcpStack();
}

Mqtt::Mqtt():
        discFlags(0),
        discFlagPos(0),
        lastConTry(0),
        lastStatus(0),
        lastDisc(0),
        configSet(false),
        conFlag(false),
        lastSentStatus(0) {
    cli.setMaxQueueSize(MQTT_QUEUE_LIMIT_BYTES);
    cli.onConnect(mqttConnectCb);
    cli.onDisconnect(mqttDisconnectCb);
    cli.onMessage(mqttMessageReceived);
}

void Mqtt::begin() {
    String shortMac = getShortMac();
    baseTopic = F("otthing/");
    baseTopic += shortMac;
    statusTopic = baseTopic + F("/status");
}

void Mqtt::onConnect() {
    portal.textAll(F("MQTT connected"));

    String topic = baseTopic + F("/+/set");
    cli.subscribe(topic.c_str(), 0);

    discFlags = 0;
    discFlagPos = DISC_OTCONTROL;
    lastDisc = 0;
    conFlag = true;
}

void Mqtt::onDisconnect(AsyncMqttClientDisconnectReason reason) {
    if (conFlag) {
        String msg = F("MQTT disconnected ");
        msg += String((int) reason);
        portal.textAll(msg);
        conFlag = false;
        numDisc++;
    }
}

bool Mqtt::connected() {
    return cli.connected();
}

void Mqtt::setConfig(const MqttConfig conf) {
    lastConTry = millis() - 8000;
    cli.disconnect(false);
    config = conf;
    bleDiscoveryEnabled.store(conf.bleDiscovery);
    cli.setServer(config.host.c_str(), conf.port);
    cli.setKeepAlive(config.keepAlive);
    cli.setCredentials(config.user.c_str(), config.pass.c_str());
    configSet = !conf.host.isEmpty();
    numDisc = 0;
}

bool Mqtt::isBLEDiscoveryEnabled() const {
    return bleDiscoveryEnabled.load();
}

uint32_t Mqtt::getNumDisc() const {
    return numDisc;
}

uint32_t Mqtt::getStatusSkipped() const {
    return statusSkipped.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusMemorySkipped() const {
    return statusMemorySkipped.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusBackpressureSkipped() const {
    return statusBackpressureSkipped.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusErrors() const {
    return statusErrors.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusSerializeErrors() const {
    return statusSerializeErrors.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusPayloadBytes() const {
    return statusPayloadBytes.load(std::memory_order_relaxed);
}

uint32_t Mqtt::getStatusPublishBlock() const {
    return statusPublishBlock.load(std::memory_order_relaxed);
}

String Mqtt::getCmdTopic(const MqttTopic topic) {
    String result = baseTopic + '/';
    result += getTopicString(topic);
    result += "/set";
    return result;
}

String Mqtt::getBaseTopic() {
    return baseTopic;
}

void Mqtt::loop() {
    if (!cli.connected() && ((millis() - lastConTry) > 10000) && WiFi.isConnected() && configSet) {
        lastConTry = millis();
        cli.disconnect(true); // reset a stalled attempt, otherwise connect() is ignored
        haDisc.defaultStateTopic = baseTopic + F("/state");
        cli.setWill(statusTopic.c_str(), 1, true, "0");
        lastSentStatus = 0;
        statusQueuedSinceDiscovery = false;
        lastDisc = millis();
        cli.connect();        
    }

    if (cli.connected()) {
        int newStatus = 1 << 0;
        if (otcontrol.masterConnected())
            newStatus |= 1 << 1;
        if (otcontrol.slaveConnected())
            newStatus |= 1 << 2;
        if (newStatus != lastSentStatus) {
            if (cli.publish(statusTopic.c_str(), 1, true, String(newStatus).c_str()) > 0)
                lastSentStatus = newStatus;
        }

        const uint32_t now = millis();
        const uint16_t allDiscFlags = (1u << (DISC_AUX + 1)) - 1;
        const bool discoveryPending = (discFlags & allDiscFlags) != allDiscFlags;
        const bool queueEmpty = cli.queueSize() == 0;
        const bool discoveryFirst = MqttSchedule::discoveryHasPriority(
            now, lastDisc, discoveryPending, statusQueuedSinceDiscovery, queueEmpty);
        if (uint32_t(now - lastStatus) > 5000 && uint32_t(now - lastStatusCheck) >= 250 &&
            !discoveryFirst) {
            lastStatusCheck = now;
            if (cli.priorityPending()) {
                if (uint32_t(now - lastBackpressureCount) >= 5000) {
                    lastBackpressureCount = now;
                    statusBackpressureSkipped.fetch_add(1, std::memory_order_relaxed);
                }
            } else {
                lastStatus = now;
                if (!MemoryPolicy::statusMayBuild(HeapDiagnostics::snapshot())) {
                    statusMemorySkipped.fetch_add(1, std::memory_order_relaxed);
                } else if (StatusGuard guard; !guard) {
                    statusSkipped.fetch_add(1, std::memory_order_relaxed);
                } else {
                    JsonDocument doc;
                    JsonObject jobj = doc.to<JsonObject>();
                    devstatus.buildDoc(jobj);
                    const size_t length = measureJson(jobj);
                    statusPayloadBytes.store(length, std::memory_order_relaxed);
                    struct {
                        JsonObject object;
                        bool failed;
                    } serialization {jobj, jobj.isNull() || doc.overflowed()};
                    devstatus.sampleMemory();
                    statusPublishBlock.store(ESP.getMaxAllocHeap(), std::memory_order_relaxed);
                    const size_t packetBytes = length + haDisc.defaultStateTopic.length() + 16;
                    const bool memoryAvailable = MemoryPolicy::statusMayPublish(
                        HeapDiagnostics::snapshot(), packetBytes);
                    const bool published = memoryAvailable && !serialization.failed &&
                        cli.publishWithWriter(haDisc.defaultStateTopic.c_str(), 0, false, length,
                            [](uint8_t* buffer, size_t size, void* context) {
                                auto* state = static_cast<decltype(serialization)*>(context);
                                state->failed = serializeJson(state->object, reinterpret_cast<char*>(buffer), size) != size;
                                return !state->failed;
                            }, &serialization, AsyncMqttClient::QueuePolicy::Status) != 0;
                    devstatus.sampleMemory();
                    if (published)
                        statusQueuedSinceDiscovery = true;
                    if (serialization.failed) {
                        statusSerializeErrors.fetch_add(1, std::memory_order_relaxed);
                        statusErrors.fetch_add(1, std::memory_order_relaxed);
                        log_w("MQTT status serialization failed");
                    } else if (!memoryAvailable) {
                        statusMemorySkipped.fetch_add(1, std::memory_order_relaxed);
                    } else if (!published) {
                        statusErrors.fetch_add(1, std::memory_order_relaxed);
                        log_w("MQTT status publish failed");
                    }
                }
                devstatus.sampleMemory();
                devstatus.sampleLoopStack();
            }
        }
        if (discoveryPending && MqttSchedule::discoveryCheckDue(now, lastDisc, lastDiscCheck)) {
            lastDiscCheck = now;
            if (cli.queueSize() == 0 &&
                MqttSchedule::discoveryMayStart(now, lastDisc, statusQueuedSinceDiscovery) &&
                MemoryPolicy::statusMayBuild(HeapDiagnostics::snapshot())) {
                lastDisc = now;
                statusQueuedSinceDiscovery = false;
                while (discFlagPos <= DISC_AUX) {
                    if ((discFlags & (1<<discFlagPos)) == 0) {
                        bool result = false;
                        switch (discFlagPos) {
                            case DISC_OTCONTROL:
                                result = otcontrol.sendDiscovery();
                                break;
                            case DISC_OTCONTROL_CAP:
                                result = otcontrol.sendCapDiscoveries();
                                break;
                            case DISC_DEVSTATUS:
                                result = devstatus.sendDiscovery();
                                break;
                            case DISC_FLAMESTATS:
                                result = flameStats.sendDiscovery();
                                break;
                            case DISC_1WIRE:
                                result = OneWireNode::sendDiscoveryAll();
                                break;
                            case DISC_BLE:
                                result = BLESensor::sendDiscoveryAll();
                                break;
                            case DISC_AUX:
                                result = true;
                                for (int i=0; i<sizeof(auxInput) / sizeof(auxInput[0]); i++) {
                                    if (!auxInput[i].sendDiscovery()) {
                                        result = false;
                                        break;
                                    }
                                }
                                break;
                        }
                        if (result)
                            discFlags |= 1<<discFlagPos;
                        discFlagPos++; // advance even on failure so one failing discovery can't block the others
                        break;
                    }
                    discFlagPos++;
                }
                if (discFlagPos > DISC_AUX)
                    discFlagPos = DISC_OTCONTROL;
            }
        }
    }
}

bool Mqtt::strToBool(const String &str) {
    return str.compareTo(F("ON")) == 0;
}

bool Mqtt::publish(String topic, JsonDocument &payload, const bool retain) {
    if (!cli.connected())
        return false;

    String ps;
    if (!payload.isNull())
        serializeJson(payload, ps);
        
    return cli.publishWithWriter(topic.c_str(), 0, retain, ps.length(),
        [](uint8_t *buffer, size_t size, void *context) {
            memcpy(buffer, static_cast<const String *>(context)->c_str(), size);
            return true;
        }, &ps, AsyncMqttClient::QueuePolicy::Discovery) > 0;
}

void Mqtt::onMessage(const char *topic, String &payload, const bool retained) {
    String topicStr = topic;
    topicStr.remove(0, baseTopic.length() + 1);
    topicStr.remove(topicStr.length() - 4, 4); // remove "/set" from end of topic

    String log = F("MQTT: ");
    log += topic;
    log += " ";
    log += payload;
    portal.textAll(log);

    if (setValue(topicStr, payload, false, retained)) {
        if ((millis() - lastStatus) < 4500)
            lastStatus = millis() - 4500;
    }
}

bool Mqtt::setValue(const String &key, const String &value, const bool viaHttp, const bool retained) {
    enum MqttTopic etop = TOPIC_UNKNOWN;
    for (int i=0; i<sizeof(topicList) / sizeof(topicList[0]); i++)
        if (key.compareTo(FPSTR(topicList[i].str)) == 0) {
            etop = topicList[i].topic;
            break;
        }

    const Sensor::Source lastSrc = viaHttp ? Sensor::SOURCE_HTTP : Sensor::SOURCE_MQTT;
    bool retain = true;

    switch (etop) {
    case TOPIC_UNKNOWN: {
        String log = F("MQTT unknown topic: ");
        log += key;
        portal.textAll(log);
        return false;
    }

    case TOPIC_OUTSIDETEMP: {
        double d = value.toFloat();
        outsideTemp.set(d, Sensor::SOURCE_MQTT, lastSrc);
        break;
    }

    case TOPIC_DHWSETTEMP: {
        double d = value.toFloat();
        otcontrol.dhwControl.setSetpoint(d, lastSrc);
        if (retained)
            otcontrol.dhwControl.resetScheduler();
        break;
    }   

    case TOPIC_DHWMODE: {
        auto mode = haDisc.strToClimateMode(value);
        if (mode != HADiscovery::MODE_UNKNOWN)
            otcontrol.setDhwCtrlMode(mode);
        break;
    }

    case TOPIC_CHSETTEMP1:
    case TOPIC_CHSETTEMP2: {
        double d = value.toFloat();
        otcontrol.setChTemp(d, (uint8_t) (etop - TOPIC_CHSETTEMP1), lastSrc);
        break;
    }

    case TOPIC_CHMINTEMP1:
    case TOPIC_CHMINTEMP2: {
        double d = value.toFloat();
        otcontrol.setFlowMin(d, (uint8_t) (etop - TOPIC_CHMINTEMP1));
        break;
    }

    case TOPIC_CHMODE1:
    case TOPIC_CHMODE2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_CHMODE1);
        auto mode = haDisc.strToClimateMode(value);
        if (mode != HADiscovery::MODE_UNKNOWN)
            otcontrol.setChCtrlMode(mode, ch);
        break;
    }

    case TOPIC_ROOMTEMP1:
    case TOPIC_ROOMTEMP2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_ROOMTEMP1);
        double d = value.toFloat();
        roomTemp[ch].set(d, Sensor::SOURCE_MQTT, lastSrc);
        otcontrol.forceFlowCalc(ch);
        break;
    }

    case TOPIC_ROOMSETPOINT1:
    case TOPIC_ROOMSETPOINT2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_ROOMSETPOINT1);
        double d = value.toFloat();
        roomSetPoint[ch].set(d, Sensor::SOURCE_MQTT, lastSrc, !retained);
        if (retained)
            otcontrol.resetScheduler(ch);
        otcontrol.forceFlowCalc(ch);
        break;
    }

    case TOPIC_ROOMMODE1:
    case TOPIC_ROOMMODE2: {
        auto mode = haDisc.strToClimateMode(value);
        if (mode != HADiscovery::MODE_UNKNOWN)
            otcontrol.setRoomMode(mode, (uint8_t) (etop - TOPIC_ROOMMODE1));
        break;
    }

    case TOPIC_OVERRIDECHON1:
    case TOPIC_OVERRIDECHON2:
        otcontrol.setOverrideChOn(strToBool(value), (uint8_t) (etop - TOPIC_OVERRIDECHON1));
        break;

    case TOPIC_OVERRIDECHFLOW1:
    case TOPIC_OVERRIDECHFLOW2:
        otcontrol.setOverrideChFlow(strToBool(value), (uint8_t) (etop - TOPIC_OVERRIDECHFLOW1));
        break;

    case TOPIC_VENTSETPOINT: {
        uint8_t val = value.toInt();
        otcontrol.ventCtrl.setVentSetpoint(val);
        break;
    }

    case TOPIC_VENTENABLE:
        otcontrol.ventCtrl.setVentEnable(strToBool(value));
        break;

    case TOPIC_OPENBYPASS:
        otcontrol.ventCtrl.setOpenBypass(strToBool(value));
        break;

    case TOPIC_AUTOBYPASS:
        otcontrol.ventCtrl.setAutoBypass(strToBool(value));
        break;

    case TOPIC_FREEVENTENABLE:
        otcontrol.ventCtrl.setFreeVentEnable(strToBool(value));
        break;

    case TOPIC_MAXMODULATION: {
        int i = value.toInt();
        otcontrol.setMaxMod(i);
        break;
    }

    case TOPIC_BYPASS:
        otcontrol.setBypass(strToBool(value));
        break;

    case TOPIC_SUMMERMODE:
        otcontrol.setSummerMode(strToBool(value));
        break;

    case TOPIC_DHWBLOCKING:
        otcontrol.setDhwBlocking(strToBool(value));
        break;

    case TOPIC_COOLINGMODE:
        otcontrol.setCoolingMode(strToBool(value));
        break;

    case TOPIC_COOLINGCTRL:
        otcontrol.setCoolingCtrl(value.toInt());
        break;

    case TOPIC_TURBOSHIFT1:
    case TOPIC_TURBOSHIFT2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_TURBOSHIFT1);
        double d = value.toFloat();
        otcontrol.setTurboShift(d, ch);
        retain = false;
        break;
    }

    case TOPIC_TURBODURATION1:
    case TOPIC_TURBODURATION2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_TURBODURATION1);
        uint32_t d = value.toInt();
        otcontrol.setTurboDuration(d, ch);
        retain = false;
        break;
    }

    case TOPIC_FLOW_OFFSET1:
    case TOPIC_FLOW_OFFSET2: {
        const uint8_t ch = (uint8_t) (etop - TOPIC_FLOW_OFFSET1);
        double d = value.toFloat();
        otcontrol.setFlowOffset(d, ch);
        retain = false;
        break;
    }

    default:
        return false;
    }

    if (viaHttp)
        sendValue(etop, value, retain);

    return true;
}

void Mqtt::sendValue(const MqttTopic topic, const String &value, const bool retain) {
    if (!connected())
        return;

    String topicStr = baseTopic + '/';
    topicStr += getTopicString(topic);
    topicStr += "/set";
    cli.publish(topicStr.c_str(), 0, retain, value.c_str());
}

String Mqtt::getTopicString(const MqttTopic topic) {
    for (int i=0; i<sizeof(topicList) / sizeof(topicList[0]); i++)
        if (topicList[i].topic == topic)
            return FPSTR(topicList[i].str);
    return "";
}

String Mqtt::getValuePath(const ValueTemplateType vt, PGM_P field, const uint8_t ch, const uint8_t ommit) {
    String result;
    String ftmp = FPSTR(field);
    bool isDataResultType = false;

    switch (vt) {
    case VALTMPL_NONE:
        return "";
        
    case VALTMPL_ROOT:
        result = F("value_json");
        break;
        
    case VALTMPL_SLAVE:
        result = F("(value_json.get('slave') or {})");
        break;

    case VALTMPL_MASTER:
        result = F("(value_json.get('master') or {})");
        isDataResultType = true;
        break;

    case VALTMPL_MASTER_ROOT:
        result = F("(value_json.get('master') or {})");
        break;

    case VALTMPL_ROOMUNIT:
        result = F("(value_json.get('roomunit') or {})");
        isDataResultType = true;
        break;

    case VALTMPL_ROOMUNIT_ROOT:
        result = F("(value_json.get('roomunit') or {})");
        break;

    case VALTMPL_HEATING_CIRCUIT:
        result = F("(value_json.get('heatercircuit', [])[#] if (value_json.get('heatercircuit', []) | length > #) else {})");
        break;

    case VALTMPL_DHW:
        result = F("(value_json.get('dhw') or {})");
        break;

    case VALTMPL_FLAMESTATS:
        result = F("((value_json.get('slave') or {}).get('flameStats') or {})");
        break;

    case VALTMPL_COOLING:
        result = F("(value_json.get('cooling') or {})");
        break;

    case VALTMPL_VENT:
        result = F("(value_json.get('vent') or {})");
        break;
    }

    bool hasDot = (ftmp.indexOf('.') > -1);

    // Pfad-Punkte abarbeiten (Zwischenschritte immer mit or {} absichern)
    while (true) {
        auto pidx = ftmp.indexOf('.');
        if (pidx > -1) {
            String subField = ftmp.substring(0, pidx);
            result = String(F("(")) + result;
            result += F(".get('");
            result += subField;
            result += F("') or {})");

            if (isDataResultType) {
                result = String(F("(")) + result;
                result += F(".get('data') or {})");
                isDataResultType = false;
            }
            
            ftmp.remove(0, pidx + 1);
        }
        else
            break;
    }

    // Das finale Feld holen (Hier KEIN or {} am Ende, damit bei Fehlen None statt {} kommt!)
    if (isDataResultType && !hasDot) {
        result = String(F("(")) + result;
        result += F(".get('");
        result += ftmp;
        result += F("') or {}).get('data')");
    } else {
        result = String(F("(")) + result;
        result += F(".get('");
        result += ftmp;
        result += F("'))");
        
        if (isDataResultType) {
            result += F(".get('data')");
        }
    }

    result = String(F("{% set tmp = ")) + result + F(" %}");

    if (ch == ommit)
        result.replace("#", "");
    else
        result.replace("#", String(ch));

    return result;
}

String Mqtt::getValueTemplate(const ValueTemplateType vt, PGM_P field, const uint8_t ch, const uint8_t ommit) {
    String result = getValuePath(vt, field, ch, ommit);
    result += F("{{ none if (tmp is not defined) else tmp }}");
    return result;
}

String Mqtt::getValueTemplateBool(const ValueTemplateType vt, PGM_P field, const uint8_t ch, const uint8_t ommit) {
    String result = getValuePath(vt, field, ch, ommit);
    result += F("{{ none if (tmp is not defined or tmp is none) else ('ON' if tmp else 'OFF') }}");
    return result;
}

String &Mqtt::getStatusTopic() {
    return statusTopic;
}