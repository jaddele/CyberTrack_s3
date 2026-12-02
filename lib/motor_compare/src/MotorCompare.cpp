#include "MotorCompare.h"
namespace cybertrack {
void MotorCompare::begin(uint32_t now) {
  if (phase_ != Phase::Idle) return;
  started_ = now; phase_ = Phase::Wait;
}
CompareStep MotorCompare::update(uint32_t now) {
  const uint32_t elapsed = now - started_;
  if (phase_ == Phase::Wait && elapsed >= 10000) {
    phase_ = Phase::Run; started_ = now;
  } else if (phase_ == Phase::Run && elapsed >= 10000) {
    phase_ = step_ == 3 ? Phase::Done : Phase::Rest; started_ = now;
  } else if (phase_ == Phase::Rest && elapsed >= 3000) {
    ++step_; phase_ = Phase::Run; started_ = now;
  }
  return {phase_ == Phase::Run, step_ < 2, (step_ % 2) == 1, phase_ == Phase::Done};
}
}
