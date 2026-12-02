#pragma once

#include <Arduino.h>
#include <driver/i2s.h>

namespace cybertrack {
enum class GreetingState : uint8_t { Idle, Queued, Playing, Done, Failed };

class AudioOutput {
 public:
  bool begin(uint8_t volumePercent = 10);
  bool requestGreeting();
  GreetingState state() const { return state_; }

 private:
  static void taskEntry(void *argument);
  void task();
  bool playGreeting();
  bool writeSilenceAndStop();
  TaskHandle_t taskHandle_ = nullptr;
  uint8_t volumePercent_ = 10;
  volatile GreetingState state_ = GreetingState::Idle;
};
}  // namespace cybertrack
