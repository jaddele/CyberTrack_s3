#pragma once
#include <stdint.h>
namespace cybertrack {
struct DiagnosticWheels { int8_t left; int8_t right; };
class AudioMotorSequence {
 public:
  DiagnosticWheels update(uint32_t now, bool ready) {
    if (phase_ == Phase::Done || phase_ == Phase::Fault) return {0, 0};
    if (phase_ == Phase::Idle) {
      if (!ready) return {0, 0};
      phase_ = Phase::Wait; started_ = now;
    } else if (!ready) {
      phase_ = Phase::Fault;
      return {0, 0};
    }
    const uint32_t elapsed = now - started_;
    if (phase_ == Phase::Wait && elapsed >= 5000) {
      phase_ = Phase::Right; started_ = now;
    } else if (phase_ == Phase::Right && elapsed >= 1000) {
      phase_ = Phase::Rest; started_ = now;
    } else if (phase_ == Phase::Rest && elapsed >= 3000) {
      phase_ = Phase::Left; started_ = now;
    } else if (phase_ == Phase::Left && elapsed >= 1000) {
      phase_ = Phase::Done;
    }
    if (phase_ == Phase::Right) return {0, 100};
    if (phase_ == Phase::Left) return {100, 0};
    return {0, 0};
  }
  bool done() const { return phase_ == Phase::Done; }
  bool fault() const { return phase_ == Phase::Fault; }
  const char *status() const {
    switch (phase_) {
      case Phase::Idle: return "WAIT GREETING / SERVICE";
      case Phase::Wait: return "MOTORS START IN 5s";
      case Phase::Right: return "RIGHT WHEEL PWM 255";
      case Phase::Rest: return "MOTORS STOP 3s";
      case Phase::Left: return "LEFT WHEEL PWM 255";
      case Phase::Done: return "TEST DONE MOTORS STOP";
      case Phase::Fault: return "FAULT MOTORS STOP";
    }
    return "FAULT MOTORS STOP";
  }
 private:
  enum class Phase { Idle, Wait, Right, Rest, Left, Done, Fault } phase_ = Phase::Idle;
  uint32_t started_ = 0;
};
}
