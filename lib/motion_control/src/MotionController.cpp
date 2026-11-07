#include "MotionController.h"

namespace cybertrack {

MotionController::MotionController()
    : connected_(false),
      commandActive_(false),
      direction_(MotionDirection::Stop),
      speedLevel_(0),
      lastCommandAtMs_(0) {}

void MotionController::setConnected(bool connected, uint32_t nowMs) {
  connected_ = connected;
  direction_ = MotionDirection::Stop;
  speedLevel_ = 0;
  commandActive_ = false;
  lastCommandAtMs_ = nowMs;
}

bool MotionController::submit(MotionDirection direction, uint8_t speedLevel,
                              uint32_t nowMs) {
  if (!connected_) {
    return false;
  }

  if (direction == MotionDirection::Stop) {
    if (speedLevel != 0) {
      return false;
    }
  } else if (speedLevel < 1 || speedLevel > 3) {
    return false;
  }

  direction_ = direction;
  speedLevel_ = speedLevel;
  commandActive_ = direction != MotionDirection::Stop;
  lastCommandAtMs_ = nowMs;
  return true;
}

WheelOutput MotionController::update(uint32_t nowMs) {
  if (!connected_ || !commandActive_) {
    return {0, 0};
  }

  // Unsigned subtraction remains correct when the 32-bit millisecond clock wraps.
  if (static_cast<uint32_t>(nowMs - lastCommandAtMs_) >= kCommandTimeoutMs) {
    direction_ = MotionDirection::Stop;
    speedLevel_ = 0;
    commandActive_ = false;
    return {0, 0};
  }

  const int16_t speed = speedForLevel(speedLevel_);
  switch (direction_) {
    case MotionDirection::Forward:
      return {speed, speed};
    case MotionDirection::Reverse:
      return {static_cast<int16_t>(-speed), static_cast<int16_t>(-speed)};
    case MotionDirection::Left:
      return {static_cast<int16_t>(-speed), speed};
    case MotionDirection::Right:
      return {speed, static_cast<int16_t>(-speed)};
    case MotionDirection::Stop:
    default:
      return {0, 0};
  }
}

int16_t MotionController::speedForLevel(uint8_t speedLevel) {
  switch (speedLevel) {
    case 1:
      return 85;
    case 2:
      return 170;
    case 3:
      return 255;
    default:
      return 0;
  }
}

}  // namespace cybertrack
