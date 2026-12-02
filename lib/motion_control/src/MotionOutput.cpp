#include "MotionOutput.h"

namespace cybertrack {
namespace {
int8_t clampWheel(int16_t value) {
  if (value > 100) return 100;
  if (value < -100) return -100;
  return static_cast<int8_t>(value);
}
}

MotionOutput WheelPwm::setWheels(int16_t left, int16_t right, uint8_t maxDuty) {
  MotionOutput output = {};
  output.left = clampWheel(left);
  output.right = clampWheel(right);

  // Hardware calibration: right IN1 is forward; left IN4 is forward.
  const uint8_t rightDuty = static_cast<uint8_t>((output.right < 0 ? -output.right : output.right) * maxDuty / 100);
  const uint8_t leftDuty = static_cast<uint8_t>((output.left < 0 ? -output.left : output.left) * maxDuty / 100);
  if (output.right > 0) output.motors.in1 = rightDuty;
  else if (output.right < 0) output.motors.in2 = rightDuty;

  if (output.left > 0) output.motors.in4 = leftDuty;
  else if (output.left < 0) output.motors.in3 = leftDuty;
  return output;
}

}  // namespace cybertrack
