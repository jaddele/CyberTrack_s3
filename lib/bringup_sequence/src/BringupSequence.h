#pragma once

#include <stdint.h>

namespace cybertrack {

struct WheelRequest {
  int8_t left;
  int8_t right;
};

enum class TestPhase : uint8_t {
  Idle,
  Countdown,
  Forward,
  PauseForward,
  Reverse,
  PauseReverse,
  TurnLeft,
  PauseLeft,
  TurnRight,
  Greeting,
  Listening,
  Fault
};

// Non-blocking power-on test. It never restarts after completion or a fault.
class BringupSequence {
 public:
  explicit BringupSequence(uint32_t countdownMs = 3000) : countdownMs_(countdownMs) {}
  void begin(uint32_t nowMs);
  WheelRequest update(uint32_t nowMs, bool serviceHealthy);
  TestPhase phase() const { return phase_; }
  const char *status() const;
  uint8_t remainingSeconds(uint32_t nowMs) const;
  bool takeGreetingRequest();
  void markGreetingComplete();
  void markGreetingFailed();

 private:
  TestPhase phase_ = TestPhase::Idle;
  uint32_t phaseStartedAt_ = 0;
  uint32_t countdownMs_;
  bool greetingPending_ = false;
};

}  // namespace cybertrack
