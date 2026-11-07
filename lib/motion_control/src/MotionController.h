#pragma once

#include <stdint.h>

namespace cybertrack {

enum class MotionDirection : uint8_t {
  Stop,
  Forward,
  Reverse,
  Left,
  Right,
};

struct WheelOutput {
  int16_t leftPwm;
  int16_t rightPwm;
};

class MotionController {
 public:
  static const uint32_t kCommandTimeoutMs = 750;

  MotionController();

  void setConnected(bool connected, uint32_t nowMs);
  bool submit(MotionDirection direction, uint8_t speedLevel, uint32_t nowMs);
  WheelOutput update(uint32_t nowMs);

 private:
  bool connected_;
  bool commandActive_;
  MotionDirection direction_;
  uint8_t speedLevel_;
  uint32_t lastCommandAtMs_;

  static int16_t speedForLevel(uint8_t speedLevel);
};

}  // namespace cybertrack
