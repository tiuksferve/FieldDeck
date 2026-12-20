// display.h — ST7789 320×240 do T-Deck via LovyanGFX (SPI partilhado, sem DMA).
#pragma once
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#include "board.h"

class LGFX_TDeck : public lgfx::LGFX_Device {
  lgfx::Panel_ST7789 panel_;
  lgfx::Bus_SPI bus_;

 public:
  LGFX_TDeck() {
    {
      auto cfg = bus_.config();
      cfg.spi_host = SPI2_HOST;  // o mesmo do SPI do Arduino (LoRa e SD)
      cfg.spi_mode = 0;
      cfg.freq_write = 40000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = false;
      cfg.dma_channel = 0;  // sem DMA: o barramento fica livre quando pushSprite volta
      cfg.pin_sclk = PIN_SPI_SCK;
      cfg.pin_mosi = PIN_SPI_MOSI;
      cfg.pin_miso = PIN_SPI_MISO;
      cfg.pin_dc = PIN_TFT_DC;
      bus_.config(cfg);
      panel_.setBus(&bus_);
    }
    {
      auto cfg = panel_.config();
      cfg.pin_cs = PIN_TFT_CS;
      cfg.pin_rst = -1;
      cfg.pin_busy = -1;
      cfg.panel_width = 240;
      cfg.panel_height = 320;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = false;
      cfg.invert = true;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = true;
      panel_.config(cfg);
    }
    setPanel(&panel_);
  }
};

// Retroiluminação do T-Deck: controlador por contagem de pulsos (16 níveis),
// como no exemplo da LilyGO — PWM não funciona bem neste driver.
void backlightSet(uint8_t level16);  // 0 = desligado, 1–16
