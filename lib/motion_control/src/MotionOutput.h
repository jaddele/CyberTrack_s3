#pragma once

#include <stdint.h>

namespace cybertrack {

struct MotorInputs {
  uint8_t in1;
  uint8_t in2;
  uint8_t in3;
  uint8_t in4;
};

struct MotionOutput {
  int8_t left;
  int8_t right;
  MotorInputs motors;
};

// Converts vehicle-relative wheel speeds into the confirmed motor-board inputs.
class WheelPwm {
 public:
  // Shared motion entry for BLE, voice, or future agent inputs.
  // maxDuty defaults to the original 0..100 PWM range; tests may choose 255.
  static MotionOutput setWheels(int16_t left, int16_t right, uint8_t maxDuty = 100);
};

}  // namespace cybertrack
