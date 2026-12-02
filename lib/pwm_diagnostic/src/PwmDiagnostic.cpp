#include "PwmDiagnostic.h"
namespace cybertrack {
void PwmDiagnostic::begin(uint32_t now) {
  if (phase_ != Phase::Idle) return;
  started_ = now; phase_ = Phase::Wait;
}
DiagnosticStep PwmDiagnostic::update(uint32_t now) {
  const uint32_t elapsed = now - started_;
  if (phase_ == Phase::Wait && elapsed >= 10000) {
    phase_ = Phase::Run; started_ = now;
  } else if (phase_ == Phase::Run && elapsed >= 1000) {
    phase_ = step_ == 5 ? Phase::Done : Phase::Rest; started_ = now;
  } else if (phase_ == Phase::Rest && elapsed >= 2000) {
    ++step_; phase_ = Phase::Run; started_ = now;
  }
  static const uint8_t duties[] = {100, 160, 255};
  const bool active = phase_ == Phase::Run;
  return {active, step_ < 3, static_cast<uint8_t>(active ? duties[step_ % 3] : 0), phase_ == Phase::Done};
}
}
