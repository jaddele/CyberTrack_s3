#include "MotorMeterSequence.h"

namespace cybertrack {
namespace {
const uint32_t kStartupWaitMs = 10000;
const uint32_t kRunMs = 10000;
const uint32_t kRestMs = 5000;
}

void MotorMeterSequence::begin(uint32_t nowMs) {
  if (phase_ != Phase::Idle) return;
  phase_ = Phase::Waiting;
  phaseStartedAt_ = nowMs;
}

MotorPwm MotorMeterSequence::activeOutput() const {
  switch (step_) {
    case 0: return {255, 0, 0, 0};  // MOTOR-A forward
    case 1: return {0, 255, 0, 0};  // MOTOR-A reverse
    case 2: return {0, 0, 255, 0};  // MOTOR-B forward
    default: return {0, 0, 0, 255}; // MOTOR-B reverse
  }
}

MotorPwm MotorMeterSequence::update(uint32_t nowMs) {
  if (phase_ == Phase::Idle || phase_ == Phase::Done) return {0, 0, 0, 0};

  const uint32_t elapsed = static_cast<uint32_t>(nowMs - phaseStartedAt_);
  if (phase_ == Phase::Waiting) {
    if (elapsed < kStartupWaitMs) return {0, 0, 0, 0};
    phase_ = Phase::Running;
    phaseStartedAt_ = nowMs;
    return activeOutput();
  }
  if (phase_ == Phase::Running) {
    if (elapsed < kRunMs) return activeOutput();
    phase_ = step_ == 3 ? Phase::Done : Phase::Resting;
    phaseStartedAt_ = nowMs;
    return {0, 0, 0, 0};
  }

  if (elapsed < kRestMs) return {0, 0, 0, 0};
  ++step_;
  phase_ = Phase::Running;
  phaseStartedAt_ = nowMs;
  return activeOutput();
}

const char *MotorMeterSequence::status() const {
  if (phase_ == Phase::Idle) return "METER TEST IDLE";
  if (phase_ == Phase::Waiting) return "STARTING IN 10s - WHEELS UP";
  if (phase_ == Phase::Resting) return "REST: ALL INPUTS LOW";
  if (phase_ == Phase::Done) return "DONE - ALL INPUTS LOW";
  switch (step_) {
    case 0: return "A FORWARD: IN1 HIGH";
    case 1: return "A REVERSE: IN2 HIGH";
    case 2: return "B FORWARD: IN3 HIGH";
    default: return "B REVERSE: IN4 HIGH";
  }
}

const char *MotorMeterSequence::measureTarget() const {
  if (phase_ == Phase::Waiting || phase_ == Phase::Resting ||
      phase_ == Phase::Done || phase_ == Phase::Idle) return "Check INx to GND";
  return step_ < 2 ? "Measure MOTOR-A OUT" : "Measure MOTOR-B OUT";
}

uint8_t MotorMeterSequence::remainingSeconds(uint32_t nowMs) const {
  uint32_t duration = 0;
  if (phase_ == Phase::Waiting) duration = kStartupWaitMs;
  else if (phase_ == Phase::Running) duration = kRunMs;
  else if (phase_ == Phase::Resting) duration = kRestMs;
  else return 0;

  const uint32_t elapsed = static_cast<uint32_t>(nowMs - phaseStartedAt_);
  if (elapsed >= duration) return 0;
  return static_cast<uint8_t>((duration - elapsed + 999) / 1000);
}

}  // namespace cybertrack
