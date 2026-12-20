#include "oled.h"
#include <Wire.h>
#include <WiFi.h>
#include <U8g2lib.h>
#include "hwdef.h"
#include "main.h"
#include "otcontrol.h"
#include "otvalues.h"
#include "sensors.h"
#include "mqtt.h"

OledDisplay oled;

static bool readSlaveIFloat(OpenThermMessageID id, double &out) {
    OTValue *v = OTValue::getSlaveValue(id);
    if (!v || !v->isSet())
        return false;
    out = static_cast<OTValueIFloat*>(v)->getValue();
    return true;
}

static bool readSlaveUFloat(OpenThermMessageID id, double &out) {
    OTValue *v = OTValue::getSlaveValue(id);
    if (!v || !v->isSet())
        return false;
    out = static_cast<OTValueUFloat*>(v)->getValue();
    return true;
}

bool OledDisplay::begin() {
    Wire.begin(GPIO_I2C_SDA, GPIO_I2C_SCL, 400000);
    Wire.setTimeOut(50);

    const uint8_t addrs[2] = {0x3C, 0x3D};
    for (uint8_t addr : addrs) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            i2cAddr = addr;
            present = true;
            break;
        }
    }

    if (!present) {
        Wire.end();
        return false;
    }

#ifdef OLED_CTRL_SSD1306
    u8g2 = new U8G2_SSD1306_128X64_NONAME_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE);
#else
    u8g2 = new U8G2_SH1106_128X64_NONAME_F_HW_I2C(U8G2_R0, U8X8_PIN_NONE);
#endif
    u8g2->setI2CAddress(static_cast<uint8_t>(i2cAddr << 1));
    u8g2->begin();
    u8g2->setContrast(200);
    drawBootSplash();

    lastRefreshMs = millis();
    lastPageSwitchMs = millis();
    return true;
}

void OledDisplay::drawBootSplash() {
    if (!u8g2) return;
    u8g2->clearBuffer();
    u8g2->drawRFrame(2, 2, 124, 60, 5);
    u8g2->setFont(u8g2_font_helvB14_tr);
    const char *title = "OTThing";
    int16_t tw = u8g2->getStrWidth(title);
    u8g2->drawStr((128 - tw) / 2, 34, title);

    u8g2->setFont(u8g2_font_6x10_tr);
    char ver[32];
    snprintf(ver, sizeof(ver), "FW %s", BUILD_VERSION);
    int16_t vw = u8g2->getStrWidth(ver);
    u8g2->drawStr((128 - vw) / 2, 50, ver);
    u8g2->sendBuffer();
}

void OledDisplay::drawBadge(int16_t x, int16_t y, const char *text, bool active) {
    u8g2->setFont(u8g2_font_5x7_tr);
    int16_t w = u8g2->getStrWidth(text) + 4;
    if (active) {
        u8g2->drawBox(x, y, w, 10);
        u8g2->setDrawColor(0);
        u8g2->drawStr(x + 2, y + 8, text);
        u8g2->setDrawColor(1);
    } else {
        u8g2->drawFrame(x, y, w, 10);
        u8g2->drawStr(x + 2, y + 8, text);
    }
}

void OledDisplay::drawFlameIcon(int16_t x, int16_t y, bool active) {
    if (active) {
        u8g2->drawDisc(x + 3, y + 6, 3);
        u8g2->drawTriangle(x, y + 6, x + 6, y + 6, x + 3, y);
        u8g2->setDrawColor(0);
        u8g2->drawPixel(x + 3, y + 6);
        u8g2->drawPixel(x + 3, y + 5);
        u8g2->setDrawColor(1);
    } else {
        u8g2->drawCircle(x + 3, y + 6, 3);
        u8g2->drawLine(x + 1, y + 4, x + 3, y);
        u8g2->drawLine(x + 5, y + 4, x + 3, y);
    }
}

void OledDisplay::drawWifiIcon(int16_t x, int16_t y, bool connected, int32_t rssi) {
    if (!connected) {
        u8g2->drawLine(x, y + 1, x + 7, y + 8);
        u8g2->drawLine(x + 7, y + 1, x, y + 8);
        return;
    }
    int bars = (rssi > -55) ? 4 : (rssi > -67) ? 3 : (rssi > -78) ? 2 : 1;
    for (int i = 0; i < 4; ++i) {
        int h = (i + 1) * 2;
        if (i < bars)
            u8g2->drawBox(x + i * 3, y + 9 - h, 2, h);
        else
            u8g2->drawFrame(x + i * 3, y + 9 - h, 2, h);
    }
}

void OledDisplay::drawStatusBar() {
    bool wifiOk = WiFi.isConnected();
    drawWifiIcon(1, 1, wifiOk, wifiOk ? WiFi.RSSI() : -100);

    drawBadge(17, 1, "M", otcontrol.masterConnected());
    drawBadge(28, 1, "S", otcontrol.slaveConnected());
    if (mqtt.connected())
        drawBadge(39, 1, "MQ", true);

    bool flame = OTValue::status ? OTValue::status->getFlame() : false;
    bool fault = OTValue::status ? OTValue::status->getFault() : false;
    bool chOn  = OTValue::status ? (OTValue::status->getChActive(0) || OTValue::status->getChActive(1)) : false;
    bool dhwOn = OTValue::status ? OTValue::status->getDhwActive() : false;

    if (fault) {
        drawBadge(94, 1, "ERR!", true);
    } else {
        drawFlameIcon(86, 1, flame);
        if (dhwOn)
            drawBadge(97, 1, "DHW", true);
        else if (chOn)
            drawBadge(102, 1, "CH", true);
        else
            drawBadge(97, 1, "IDL", false);
    }

    // Page indicator dots on far right (top bar)
    if (!configMode) {
        for (uint8_t i = 0; i < NUM_PAGES; ++i) {
            int16_t dx = 124;
            int16_t dy = 2 + i * 3;
            if (i == page)
                u8g2->drawBox(dx, dy, 3, 2);
            else
                u8g2->drawPixel(dx + 1, dy);
        }
    }

    u8g2->drawHLine(0, 12, 128);
}

void OledDisplay::drawConfigPage() {
    u8g2->setFont(u8g2_font_helvB10_tr);
    u8g2->drawStr(14, 29, "CONFIG MODE");

    u8g2->setFont(u8g2_font_6x10_tr);
    u8g2->drawStr(4, 44, "AP:  " AP_SSID);
    char ipBuf[28];
    snprintf(ipBuf, sizeof(ipBuf), "IP:  %s", WiFi.softAPIP().toString().c_str());
    u8g2->drawStr(4, 58, ipBuf);
}

void OledDisplay::drawBoilerPage() {
    double flow = 0, ret = 0, press = 0, mod = 0;
    bool hasFlow  = readSlaveIFloat(OpenThermMessageID::Tboiler, flow);
    bool hasRet   = readSlaveIFloat(OpenThermMessageID::Tret, ret);
    bool hasPress = readSlaveIFloat(OpenThermMessageID::CHPressure, press);
    bool hasMod   = readSlaveUFloat(OpenThermMessageID::RelModLevel, mod);

    // Left hero: Flow temperature
    u8g2->setFont(u8g2_font_5x7_tr);
    u8g2->drawStr(2, 22, "FLOW");

    char buf[20];
    u8g2->setFont(u8g2_font_helvB18_tr);
    if (hasFlow)
        snprintf(buf, sizeof(buf), "%.1f", flow);
    else
        snprintf(buf, sizeof(buf), "--.-");
    u8g2->drawStr(2, 44, buf);
    int16_t fw = u8g2->getStrWidth(buf);
    u8g2->setFont(u8g2_font_6x10_tr);
    u8g2->drawStr(4 + fw, 32, "C");

    // Vertical divider
    u8g2->drawVLine(70, 15, 32);

    // Right column: Return & Pressure
    u8g2->setFont(u8g2_font_5x7_tr);
    u8g2->drawStr(75, 22, "RETURN");
    u8g2->setFont(u8g2_font_6x10_tr);
    if (hasRet)
        snprintf(buf, sizeof(buf), "%.1f C", ret);
    else
        snprintf(buf, sizeof(buf), "--.- C");
    u8g2->drawStr(75, 32, buf);

    u8g2->setFont(u8g2_font_5x7_tr);
    u8g2->drawStr(75, 40, "PRESS");
    u8g2->setFont(u8g2_font_6x10_tr);
    if (hasPress)
        snprintf(buf, sizeof(buf), "%.2f b", press);
    else
        snprintf(buf, sizeof(buf), "--.--");
    u8g2->drawStr(75, 49, buf);

    // Bottom modulation bar
    u8g2->setFont(u8g2_font_5x7_tr);
    if (hasMod)
        snprintf(buf, sizeof(buf), "MOD %3.0f%%", mod);
    else
        snprintf(buf, sizeof(buf), "MOD  --%%");
    u8g2->drawStr(2, 62, buf);

    const int16_t barX = 48;
    const int16_t barW = 78;
    u8g2->drawFrame(barX, 55, barW, 8);
    if (hasMod && mod > 0.0) {
        double clamped = (mod > 100.0) ? 100.0 : mod;
        int16_t fillW = static_cast<int16_t>(((barW - 2) * clamped) / 100.0);
        if (fillW > 0)
            u8g2->drawBox(barX + 1, 56, fillW, 6);
    }
}

void OledDisplay::drawClimatePage() {
    double rTemp = 0, rSet = 0, outT = 0, dhwT = 0;
    bool hasRoom = roomTemp[0].get(rTemp);
    bool hasSet  = roomSetPoint[0].get(rSet);
    bool hasOut  = outsideTemp.get(outT);
    bool hasDhw  = readSlaveIFloat(OpenThermMessageID::Tdhw, dhwT);
    double dhwSet = otcontrol.dhwControl.getTemp();

    char line[32];
    u8g2->setFont(u8g2_font_6x10_tr);

    // Row 1: Room actual -> setpoint
    if (hasRoom && hasSet)
        snprintf(line, sizeof(line), "ROOM %4.1f -> %.1fC", rTemp, rSet);
    else if (hasRoom)
        snprintf(line, sizeof(line), "ROOM %4.1f C", rTemp);
    else if (hasSet)
        snprintf(line, sizeof(line), "SET  %4.1f C", rSet);
    else
        snprintf(line, sizeof(line), "ROOM  --.- C");
    u8g2->drawStr(2, 26, line);

    // Row 2: Outside temperature
    if (hasOut)
        snprintf(line, sizeof(line), "OUT  %4.1f C", outT);
    else
        snprintf(line, sizeof(line), "OUT   --.- C");
    u8g2->drawStr(2, 40, line);

    // Row 3: DHW temperature / setpoint
    if (hasDhw && dhwSet > 0.0)
        snprintf(line, sizeof(line), "DHW  %4.1f / %.0fC", dhwT, dhwSet);
    else if (hasDhw)
        snprintf(line, sizeof(line), "DHW  %4.1f C", dhwT);
    else if (dhwSet > 0.0)
        snprintf(line, sizeof(line), "DHW  SET %.0f C", dhwSet);
    else
        snprintf(line, sizeof(line), "DHW   --.- C");
    u8g2->drawStr(2, 54, line);

    u8g2->setFont(u8g2_font_5x7_tr);
    snprintf(line, sizeof(line), "HC1:%s  DHW:%s",
             (OTValue::status && OTValue::status->getChActive(0)) ? "ON" : "OFF",
             (OTValue::status && OTValue::status->getDhwActive()) ? "ON" : "OFF");
    u8g2->drawStr(2, 63, line);
}

void OledDisplay::drawSystemPage() {
    char line[32];
    u8g2->setFont(u8g2_font_6x10_tr);

    if (WiFi.isConnected())
        snprintf(line, sizeof(line), "IP: %s", WiFi.localIP().toString().c_str());
    else
        snprintf(line, sizeof(line), "WiFi: disconnected");
    u8g2->drawStr(2, 26, line);

    snprintf(line, sizeof(line), "HOST: %.14s", WiFi.getHostname());
    u8g2->drawStr(2, 39, line);

    uint32_t up = millis() / 1000UL;
    uint32_t days = up / 86400UL;
    uint32_t hrs  = (up % 86400UL) / 3600UL;
    uint32_t mins = (up % 3600UL) / 60UL;
    if (days > 0)
        snprintf(line, sizeof(line), "UP: %lud %02luh %02lum", (unsigned long)days, (unsigned long)hrs, (unsigned long)mins);
    else
        snprintf(line, sizeof(line), "UP: %02luh %02lum", (unsigned long)hrs, (unsigned long)mins);
    u8g2->drawStr(2, 51, line);

    u8g2->setFont(u8g2_font_5x7_tr);
    snprintf(line, sizeof(line), "FW %s  RSSI %ddB", BUILD_VERSION, WiFi.isConnected() ? WiFi.RSSI() : 0);
    u8g2->drawStr(2, 63, line);
}

void OledDisplay::loop() {
    if (!present || !u8g2)
        return;

    uint32_t now = millis();
    if (!configMode && (now - lastPageSwitchMs) >= PAGE_INTERVAL_MS) {
        lastPageSwitchMs = now;
        page = static_cast<uint8_t>((page + 1) % NUM_PAGES);
    }

    if ((now - lastRefreshMs) < REFRESH_MS)
        return;
    lastRefreshMs = now;

    u8g2->clearBuffer();
    drawStatusBar();

    if (configMode) {
        drawConfigPage();
    } else {
        switch (page) {
            case 0: drawBoilerPage();  break;
            case 1: drawClimatePage(); break;
            default: drawSystemPage(); break;
        }
    }

    u8g2->sendBuffer();
}
