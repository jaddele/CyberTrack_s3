#include "MotorSequence.h"

namespace cybertrack {
void MotorSequence::begin(uint32_t nowMs) {
  if (phase_ != Phase::Idle) return;
  phase_ = Phase::Waiting;
  phaseStartedAt_ = nowMs;
}

MotorPwm MotorSequence::update(uint32_t nowMs) {
  if (phase_ == Phase::Idle || phase_ == Phase::Done) return {0,0,0,0};
  if (phase_ == Phase::Running) {
    const MotorPwm output = pulse_.update(nowMs);
    if (pulse_.active()) return output;
    if (step_ == 3) phase_ = Phase::Done;
    else {
      ++step_;
      phase_ = Phase::Resting;
    }
    phaseStartedAt_ = nowMs;
    return {0,0,0,0};
  }

  const uint32_t waitMs = phase_ == Phase::Waiting ? 2000 : 1000;
  if (static_cast<uint32_t>(nowMs-phaseStartedAt_) < waitMs) return {0,0,0,0};
  const MotorChannel channel = step_ < 2 ? MotorChannel::Right : MotorChannel::Left;
  const MotorDirection direction = (step_ % 2 == 0) ? MotorDirection::Positive
                                                  : MotorDirection::Negative;
  if (!pulse_.start(channel, direction, nowMs)) {
    phase_ = Phase::Done;
    return {0,0,0,0};
  }
  phase_ = Phase::Running;
  return pulse_.update(nowMs);
}

const char *MotorSequence::status() const {
  switch (phase_) {
    case Phase::Idle: return "MOTORS IDLE";
    case Phase::Waiting: return "START IN 2s - LIFT WHEELS";
    case Phase::Resting: return "STOP - REST 1 SECOND";
    case Phase::Done: return "TEST DONE - MOTORS STOPPED";
    case Phase::Running:
      switch (step_) {
        case 0: return "RIGHT A: POSITIVE 0.5s";
        case 1: return "RIGHT A: NEGATIVE 0.5s";
        case 2: return "LEFT B: POSITIVE 0.5s";
        default: return "LEFT B: NEGATIVE 0.5s";
      }
  }
  return "MOTORS IDLE";
}
}  // namespace cybertrack
