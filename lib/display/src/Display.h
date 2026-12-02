#pragma once

#include <Arduino.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>
#include <U8g2_for_Adafruit_GFX.h>

namespace cybertrack {
struct AudioDisplayStatus {
  uint16_t acRms;
  int16_t dcOffset;
  uint32_t frames;
  uint32_t sentFrames;
  uint32_t recognized;
};

struct MotorDisplayStatus {
  int8_t left;
  int8_t right;
  uint32_t pwmFrequencyHz;
  uint32_t pwmDuty[4];
};

class Display {
 public:
  Display();
  bool begin();
  void show(const char *phase, uint8_t seconds, const char *connection,
            const AudioDisplayStatus &audio, const MotorDisplayStatus &motors,
            const char *transcript, uint32_t nowMs,
            const char *diagnosticStatus = nullptr);
  void showMotorDiagnostic(const char *phase, const char *label,
                           const MotorDisplayStatus &motors);
  void showStartupError(const char *message);
  uint32_t renderedFrames() const { return renderedFrames_; }

 private:
  struct Snapshot {
    char phase[48];
    char connection[96];
    char transcript[512];
    char error[96];
    char diagnosticStatus[64];
    AudioDisplayStatus audio;
    MotorDisplayStatus motors;
    uint8_t seconds;
    bool startupError;
    bool motorOnly;
  };

  class Panel : public Adafruit_ST7789 {
   public:
    explicit Panel(SPIClass *spi) : Adafruit_ST7789(spi, -1, 44, 7) {}
    void begin(uint32_t frequency = 0) override;
  };

  static void taskEntry(void *argument);
  void task();
  void render(const Snapshot &snapshot, bool force);
  void drawTranscript(const char *text, bool force, uint32_t nowMs);
  SPIClass spi_;
  Panel panel_;
  U8G2_FOR_ADAFRUIT_GFX chinese_;
  QueueHandle_t snapshots_ = nullptr;
  TaskHandle_t taskHandle_ = nullptr;
  uint32_t lastScrollAt_ = 0;
  uint32_t lastMeterAt_ = 0;
  uint16_t meterWidth_ = 0;
  uint8_t scrollLine_ = 0;
  Snapshot lastSnapshot_ = {};
  bool hasSnapshot_ = false;
  volatile uint32_t renderedFrames_ = 0;
};
}  // namespace cybertrack
