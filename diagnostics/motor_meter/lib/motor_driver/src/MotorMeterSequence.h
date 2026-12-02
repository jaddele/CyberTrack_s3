#pragma once

#include "MotorPulse.h"

namespace cybertrack {

// A one-shot, fixed-level sequence for measuring the four driver input pins.
// Values use MotorPwm's 0/255 convention, but are written as digital levels.
class MotorMeterSequence {
 public:
  void begin(uint32_t nowMs);
  MotorPwm update(uint32_t nowMs);
  bool finished() const { return phase_ == Phase::Done; }
  const char *status() const;
  const char *measureTarget() const;
  uint8_t remainingSeconds(uint32_t nowMs) const;

 private:
  enum class Phase : uint8_t { Idle, Waiting, Running, Resting, Done };
  MotorPwm activeOutput() const;

  Phase phase_ = Phase::Idle;
  uint8_t step_ = 0;
  uint32_t phaseStartedAt_ = 0;
};

}  // namespace cybertrack
