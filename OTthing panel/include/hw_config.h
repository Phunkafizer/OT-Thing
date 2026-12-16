#pragma once

#include <Arduino.h>

namespace hw {

constexpr int LCD_WIDTH        = 240;
constexpr int LCD_HEIGHT       = 240;
constexpr uint32_t LCD_BL_FREQ = 5000;
constexpr uint8_t  LCD_BL_RES  = 8;

#if defined(TARGET_M5STACK_DIAL)

constexpr const char *TARGET_NAME = "M5Stack Dial";
constexpr bool HAS_PSRAM          = false;
constexpr bool HAS_AMBIENT_LEDS   = false;
constexpr bool HAS_BUZZER         = true;

// Power-hold pin (must stay HIGH for battery operation)
constexpr int PIN_POWER_HOLD    = 46;

// GC9A01 240x240 Round IPS Display (SPI2)
constexpr int PIN_LCD_SCLK      = 6;
constexpr int PIN_LCD_MOSI      = 5;
constexpr int PIN_LCD_MISO      = -1;
constexpr int PIN_LCD_CS        = 7;
constexpr int PIN_LCD_DC        = 4;
constexpr int PIN_LCD_RST       = 8;
constexpr int PIN_LCD_BL        = 9;

// FT3267 Capacitive Touch Controller (I2C)
constexpr int PIN_TOUCH_SDA     = 11;
constexpr int PIN_TOUCH_SCL     = 12;
constexpr int PIN_TOUCH_INT     = 14;
constexpr int PIN_TOUCH_RST     = -1;
constexpr uint8_t TOUCH_I2C_ADDR = 0x38;

// Rotary Encoder & Front Push Button
constexpr int PIN_ENC_A         = 41;
constexpr int PIN_ENC_B         = 40;
constexpr int PIN_ENC_SW        = 42;
constexpr int ENC_STEPS_PER_DETENT = 4;

// Piezo Buzzer
constexpr int PIN_BUZZER        = 3;

#else // TARGET_CROWPANEL_128 (default)

constexpr const char *TARGET_NAME = "CrowPanel 1.28";
constexpr bool HAS_PSRAM          = true;
constexpr bool HAS_AMBIENT_LEDS   = true;
constexpr bool HAS_BUZZER         = false;

// Board power / auxiliary outputs (initialized HIGH on boot per Elecrow reference)
constexpr int PIN_POWER_OUT1    = 1;
constexpr int PIN_POWER_OUT2    = 2;
constexpr int PIN_POWER_LED     = 40;

// GC9A01 240x240 Round IPS Display (SPI2)
constexpr int PIN_LCD_SCLK      = 10;
constexpr int PIN_LCD_MOSI      = 11;
constexpr int PIN_LCD_MISO      = -1;
constexpr int PIN_LCD_CS        = 9;
constexpr int PIN_LCD_DC        = 3;
constexpr int PIN_LCD_RST       = 14;
constexpr int PIN_LCD_BL        = 46;

// CST816D Capacitive Touch Controller (I2C)
constexpr int PIN_TOUCH_SDA     = 6;
constexpr int PIN_TOUCH_SCL     = 7;
constexpr int PIN_TOUCH_INT     = 5;
constexpr int PIN_TOUCH_RST     = 13;
constexpr uint8_t TOUCH_I2C_ADDR = 0x15;

// Rotary Encoder & Push Switch
constexpr int PIN_ENC_A         = 45;
constexpr int PIN_ENC_B         = 42;
constexpr int PIN_ENC_SW        = 41;
constexpr int ENC_STEPS_PER_DETENT = 2;

// 5x WS2812 Ambient RGB LEDs
constexpr int PIN_AMBIENT_LED   = 48;
constexpr int NUM_RGB_LEDS      = 5;

#endif

} // namespace hw
