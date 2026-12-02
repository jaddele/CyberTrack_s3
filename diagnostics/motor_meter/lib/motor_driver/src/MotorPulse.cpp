#include "MotorPulse.h"

namespace cybertrack {
bool MotorPulse::start(MotorChannel channel, MotorDirection direction,
                       uint32_t nowMs) {
  if (channel != MotorChannel::Right && channel != MotorChannel::Left) return false;
  if (direction != MotorDirection::Positive && direction != MotorDirection::Negative) return false;
  if (active_ || (resting_ && static_cast<uint32_t>(nowMs-stoppedAt_) < 200)) return false;

  output_ = {0, 0, 0, 0};
  if (channel == MotorChannel::Right) {
    if (direction == MotorDirection::Positive) output_.in1 = 100;
    else output_.in2 = 100;
  } else {
    if (direction == MotorDirection::Positive) output_.in3 = 100;
    else output_.in4 = 100;
  }
  startedAt_ = nowMs;
  active_ = true;
  resting_ = false;
  return true;
}

void MotorPulse::stop(uint32_t nowMs) {
  if (active_) {
    stoppedAt_ = nowMs;
    resting_ = true;
  }
  active_ = false;
  output_ = {0, 0, 0, 0};
}

MotorPwm MotorPulse::update(uint32_t nowMs) {
  if (active_ && static_cast<uint32_t>(nowMs-startedAt_) >= 500) stop(nowMs);
  return output_;
}
}  // namespace cybertrack
