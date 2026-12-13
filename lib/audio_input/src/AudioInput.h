#pragma once

#include <Arduino.h>
#include <driver/i2s.h>

namespace cybertrack {

constexpr size_t kAudioFrameSamples = 320;  // 20 ms at 16 kHz
struct AudioFrame {
  uint32_t capturedAt;
  int16_t samples[kAudioFrameSamples];
  uint16_t rawRms;
  uint16_t acRms;
  int16_t dcOffset;
  uint16_t clippedSamples;
};

class AudioInput {
 public:
  bool begin();
  bool receive(AudioFrame &frame);
  uint32_t droppedFrames() const { return droppedFrames_; }
  uint32_t framesCaptured() const { return framesCaptured_; }

 private:
  static void taskEntry(void *argument);
  void task();
  QueueHandle_t frames_ = nullptr;
  volatile uint32_t droppedFrames_ = 0;
  volatile uint32_t framesCaptured_ = 0;
  bool ready_ = false;
};
}  // namespace cybertrack
