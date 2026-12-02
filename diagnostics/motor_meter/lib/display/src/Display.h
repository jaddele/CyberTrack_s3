#pragma once

#include <Adafruit_ST7789.h>
#include <SPI.h>

namespace cybertrack {

// Confirmed 2026-11-18: SCL=D10, SDA=D9, RST=D8, DC=D7, CS=GND.
// SCL/SDA on this module are SPI signals. No MISO is connected.
class Display {
 public:
  Display();
  void begin(uint8_t spiMode = SPI_MODE3);
  void showColor(uint16_t color);
  void showTestCard();
  void showMotorStatus(const char *text);
  void showMeterStatus(const char *phase, const char *target,
                       const char *inputLevels);
  void showMeterCountdown(uint8_t secondsRemaining);

 private:
  // ST7789::init calls virtual begin() before sending initialization commands.
  // Cap the speed there: setSPISpeed() after init is too late for those commands.
  class Panel : public Adafruit_ST7789 {
   public:
    explicit Panel(SPIClass *spi) : Adafruit_ST7789(spi, -1, 44, 7) {}
    void begin(uint32_t frequency = 0) override;
  };
  SPIClass spi_;
  Panel panel_;
};

}  // namespace cybertrack
