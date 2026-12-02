#include "Display.h"

namespace cybertrack {

Display::Display() : spi_(FSPI), panel_(&spi_) {}

void Display::Panel::begin(uint32_t frequency) {
  (void)frequency;
  Adafruit_ST7789::begin(1000000);
}

void Display::begin(uint8_t spiMode) {
  // Explicit GPIO numbers: D10=GPIO9 (clock), D9=GPIO8 (MOSI).
  spi_.begin(9, -1, 8, -1);
  panel_.init(240, 240, spiMode);
  // Mounting orientation: rotate every drawing operation by 180 degrees.
  panel_.setRotation(2);
  panel_.setTextWrap(false);
}

void Display::showColor(uint16_t color) { panel_.fillScreen(color); }

void Display::showTestCard() {
  panel_.fillScreen(ST77XX_BLACK);
  panel_.drawRect(0, 0, 240, 240, ST77XX_WHITE);
  panel_.setTextColor(ST77XX_WHITE);
  panel_.setTextSize(2);
  panel_.setCursor(12, 20);
  panel_.print("CyberTrack S3");
  panel_.setCursor(12, 52);
  panel_.print("ST7789 240x240");
  panel_.fillRect(12, 96, 66, 48, ST77XX_RED);
  panel_.fillRect(87, 96, 66, 48, ST77XX_GREEN);
  panel_.fillRect(162, 96, 66, 48, ST77XX_BLUE);
  panel_.setCursor(12, 170);
  panel_.print("AUTO TEST V4");
  panel_.setTextSize(1);
  panel_.setCursor(12, 208);
  panel_.print("Power-on test runs once.");
}

void Display::showMotorStatus(const char *text) {
  panel_.fillRect(12, 196, 216, 32, ST77XX_BLACK);
  panel_.setTextSize(1);
  panel_.setTextColor(ST77XX_WHITE);
  panel_.setCursor(12, 200);
  panel_.print(text);
}

void Display::showMeterStatus(const char *phase, const char *target,
                              const char *inputLevels) {
  panel_.fillScreen(ST77XX_BLACK);
  panel_.drawRect(0, 0, 240, 240, ST77XX_WHITE);
  panel_.setTextColor(ST77XX_WHITE);
  panel_.setTextSize(1);
  panel_.setCursor(12, 14);
  panel_.print("MOTOR METER TEST");
  panel_.setCursor(12, 40);
  panel_.print(phase);
  panel_.setCursor(12, 64);
  panel_.print(inputLevels);
  panel_.setCursor(12, 92);
  panel_.print(target);
  panel_.setCursor(12, 132);
  panel_.print("Inputs: red probe INx / black GND");
  panel_.setCursor(12, 152);
  panel_.print("Outputs: red/black across OUT pair");
  panel_.setCursor(12, 182);
  panel_.print("Active 10s; all-low rest 5s");
  panel_.setCursor(12, 208);
  panel_.print("Wheels lifted; no serial needed");
  showMeterCountdown(0);
}

void Display::showMeterCountdown(uint8_t secondsRemaining) {
  panel_.fillRect(12, 108, 216, 16, ST77XX_BLACK);
  panel_.setTextColor(ST77XX_WHITE);
  panel_.setTextSize(1);
  panel_.setCursor(12, 108);
  panel_.print("Phase time remaining: ");
  panel_.print(secondsRemaining);
  panel_.print("s   ");
}

}  // namespace cybertrack
