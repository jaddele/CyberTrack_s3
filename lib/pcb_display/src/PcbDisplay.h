#pragma once

#include <Arduino.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include <U8g2_for_Adafruit_GFX.h>

namespace cybertrack {
struct PcbScreen {
  char title[32] = "PCB M01 BRINGUP";
  char phase[40] = "STOPPED";
  char network[40] = "USB: i m s r R l L 0";
  char hardware[40] = "MCP23008 CHECK";
  char hint[40] = "USB: i m s r R l L 0";
  char qr[96] = "";
  char transcript[384] = "";
  uint16_t ac = 0;
  int16_t dc = 0;
  uint32_t mic = 0, tx = 0, text = 0;
  bool audio = false;
  bool colorTest = false;
};

class PcbDisplay {
 public:
  bool begin();
  void show(const PcbScreen &screen);
 private:
  class Panel : public Adafruit_ST7789 {
   public:
    explicit Panel(SPIClass *spi) : Adafruit_ST7789(spi, -1, 44, 7) {}
    void begin(uint32_t = 0) override { Adafruit_ST7789::begin(1000000); }
  };
  static void entry(void *self);
  void task();
  void render(const PcbScreen &screen);
  void renderColorTest();
  SPIClass spi_{FSPI};
  Panel panel_{&spi_};
  U8G2_FOR_ADAFRUIT_GFX chinese_;
  QueueHandle_t queue_ = nullptr;
};
}  // namespace cybertrack
