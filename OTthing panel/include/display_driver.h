#pragma once

#include <LovyanGFX.hpp>
#include "hw_config.h"

class PanelDisplay : public lgfx::LGFX_Device {
    lgfx::Panel_GC9A01 _panel;
    lgfx::Bus_SPI      _bus;
    lgfx::Light_PWM    _light;

public:
    PanelDisplay() {
        {
            auto cfg = _bus.config();
            cfg.spi_host    = SPI2_HOST;
            cfg.spi_mode    = 0;
            cfg.freq_write  = 80000000;
            cfg.freq_read   = 16000000;
            cfg.spi_3wire   = true;
            cfg.use_lock    = true;
            cfg.dma_channel = SPI_DMA_CH_AUTO;
            cfg.pin_sclk    = hw::PIN_LCD_SCLK;
            cfg.pin_mosi    = hw::PIN_LCD_MOSI;
            cfg.pin_miso    = hw::PIN_LCD_MISO;
            cfg.pin_dc      = hw::PIN_LCD_DC;
            _bus.config(cfg);
            _panel.setBus(&_bus);
        }

        {
            auto cfg = _panel.config();
            cfg.pin_cs          = hw::PIN_LCD_CS;
            cfg.pin_rst         = hw::PIN_LCD_RST;
            cfg.pin_busy        = -1;
            cfg.memory_width    = hw::LCD_WIDTH;
            cfg.memory_height   = hw::LCD_HEIGHT;
            cfg.panel_width     = hw::LCD_WIDTH;
            cfg.panel_height    = hw::LCD_HEIGHT;
            cfg.offset_x        = 0;
            cfg.offset_y        = 0;
            cfg.offset_rotation = 0;
            cfg.dummy_read_pixel = 8;
            cfg.dummy_read_bits  = 1;
            cfg.readable        = false;
            cfg.invert          = true;
            cfg.rgb_order       = false;
            cfg.dlen_16bit      = false;
            cfg.bus_shared      = false;
            _panel.config(cfg);
        }

        {
            auto cfg = _light.config();
            cfg.pin_bl      = hw::PIN_LCD_BL;
            cfg.invert      = false;
            cfg.freq        = hw::LCD_BL_FREQ;
            cfg.pwm_channel = 0;
            _light.config(cfg);
            _panel.setLight(&_light);
        }

        setPanel(&_panel);
    }
};
