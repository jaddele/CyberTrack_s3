#include "BringupSequence.h"

namespace cybertrack {
namespace {
const uint32_t kMotionMs = 5000;
const uint32_t kPauseMs = 1000;
}

void BringupSequence::begin(uint32_t nowMs) {
  if (phase_ != TestPhase::Idle) return;
  phase_ = TestPhase::Countdown;
  phaseStartedAt_ = nowMs;
}

WheelRequest BringupSequence::update(uint32_t nowMs, bool serviceHealthy) {
  if (phase_ == TestPhase::Listening || phase_ == TestPhase::Greeting) {
    if (!serviceHealthy) {
      phase_ = TestPhase::Fault;
      greetingPending_ = false;
    }
    return {0, 0};
  }
  if (phase_ == TestPhase::Idle || phase_ == TestPhase::Fault) {
    return {0, 0};
  }
  if (!serviceHealthy) {
    phase_ = TestPhase::Fault;
    greetingPending_ = false;
    return {0, 0};
  }

  uint32_t duration = 0;
  switch (phase_) {
    case TestPhase::Countdown: duration = countdownMs_; break;
    case TestPhase::Forward:
    case TestPhase::Reverse:
    case TestPhase::TurnLeft:
    case TestPhase::TurnRight: duration = kMotionMs; break;
    case TestPhase::PauseForward:
    case TestPhase::PauseReverse:
    case TestPhase::PauseLeft: duration = kPauseMs; break;
    default: return {0, 0};
  }

  if (static_cast<uint32_t>(nowMs - phaseStartedAt_) >= duration) {
    const TestPhase previous = phase_;
    phaseStartedAt_ = nowMs;
    switch (previous) {
      case TestPhase::Countdown: phase_ = TestPhase::Forward; break;
      case TestPhase::Forward: phase_ = TestPhase::PauseForward; break;
      case TestPhase::PauseForward: phase_ = TestPhase::Reverse; break;
      case TestPhase::Reverse: phase_ = TestPhase::PauseReverse; break;
      case TestPhase::PauseReverse: phase_ = TestPhase::TurnLeft; break;
      case TestPhase::TurnLeft: phase_ = TestPhase::PauseLeft; break;
      case TestPhase::PauseLeft: phase_ = TestPhase::TurnRight; break;
      case TestPhase::TurnRight:
        phase_ = TestPhase::Greeting;
        greetingPending_ = true;
        break;
      default: phase_ = TestPhase::Fault; break;
    }
  }

  switch (phase_) {
    case TestPhase::Forward: return {100, 100};
    case TestPhase::Reverse: return {-100, -100};
    case TestPhase::TurnLeft: return {-100, 100};
    case TestPhase::TurnRight: return {100, -100};
    default: return {0, 0};
  }
}

const char *BringupSequence::status() const {
  switch (phase_) {
    case TestPhase::Idle: return "WAITING FOR AUDIO SERVICE";
    case TestPhase::Countdown: return "MOTORS STARTING";
    case TestPhase::Forward: return "FORWARD 5s";
    case TestPhase::PauseForward: return "STOP: 1s";
    case TestPhase::Reverse: return "REVERSE 5s";
    case TestPhase::PauseReverse: return "STOP: 1s";
    case TestPhase::TurnLeft: return "TURN LEFT 5s";
    case TestPhase::PauseLeft: return "STOP: 1s";
    case TestPhase::TurnRight: return "TURN RIGHT 5s";
    case TestPhase::Greeting: return "SPEAKING GREETING";
    case TestPhase::Listening: return "LISTENING";
    case TestPhase::Fault: return "STOPPED - CHECK CONNECTION";
  }
  return "STOPPED";
}

uint8_t BringupSequence::remainingSeconds(uint32_t nowMs) const {
  uint32_t duration = 0;
  switch (phase_) {
    case TestPhase::Countdown: duration = countdownMs_; break;
    case TestPhase::Forward:
    case TestPhase::Reverse:
    case TestPhase::TurnLeft:
    case TestPhase::TurnRight: duration = kMotionMs; break;
    case TestPhase::PauseForward:
    case TestPhase::PauseReverse:
    case TestPhase::PauseLeft: duration = kPauseMs; break;
    default: return 0;
  }
  const uint32_t elapsed = static_cast<uint32_t>(nowMs - phaseStartedAt_);
  if (elapsed >= duration) return 0;
  return static_cast<uint8_t>((duration - elapsed + 999) / 1000);
}

bool BringupSequence::takeGreetingRequest() {
  const bool request = greetingPending_;
  greetingPending_ = false;
  return request;
}

void BringupSequence::markGreetingComplete() {
  if (phase_ == TestPhase::Greeting) phase_ = TestPhase::Listening;
}

void BringupSequence::markGreetingFailed() {
  if (phase_ == TestPhase::Greeting) {
    phase_ = TestPhase::Fault;
    greetingPending_ = false;
  }
}

}  // namespace cybertrack
