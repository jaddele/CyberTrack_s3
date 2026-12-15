#pragma once

#include <Arduino.h>
#include <atomic>
#include <driver/i2s.h>

namespace cybertrack {
enum class GreetingState : uint8_t { Idle, Queued, Playing, Done, Failed };

class AudioOutput {
 public:
  bool begin(uint8_t volumePercent = 10);
  // M01 can explicitly replay a completed test. Automatic greetings remain one-shot.
  bool requestGreeting(bool allowReplay = false);
  // Caller owns the PCM until state() reports Done or Failed.
  bool requestReply(const int16_t *pcm, uint32_t count);
  GreetingState state() const { return state_.load(); }

 private:
  static void taskEntry(void *argument);
  void task();
  bool play(const int16_t *pcm, uint32_t count);
  bool writeSilenceAndStop();
  TaskHandle_t taskHandle_ = nullptr;
  uint8_t volumePercent_ = 10;
  std::atomic<GreetingState> state_{GreetingState::Idle};
  const int16_t *pcm_ = nullptr;
  uint32_t count_ = 0;
};
}  // namespace cybertrack
