#pragma once
#include "MotorPulse.h"

namespace cybertrack {
// One power-on sequence, independent of the screen, Serial and GPIO hardware.
class MotorSequence {
 public:
  void begin(uint32_t nowMs);
  MotorPwm update(uint32_t nowMs);
  bool finished() const { return phase_ == Phase::Done; }
  const char *status() const;

 private:
  enum class Phase { Idle, Waiting, Running, Resting, Done };
  Phase phase_ = Phase::Idle;
  uint8_t step_ = 0;
  uint32_t phaseStartedAt_ = 0;
  MotorPulse pulse_;
};
}  // namespace cybertrack
