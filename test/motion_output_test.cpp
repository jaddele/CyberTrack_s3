#include "MotionOutput.h"

#include <cassert>

using cybertrack::MotionOutput;
using cybertrack::WheelPwm;

static void expect(const MotionOutput &output, int left, int right,
                   unsigned char in1, unsigned char in2,
                   unsigned char in3, unsigned char in4) {
  assert(output.left == left);
  assert(output.right == right);
  assert(output.motors.in1 == in1);
  assert(output.motors.in2 == in2);
  assert(output.motors.in3 == in3);
  assert(output.motors.in4 == in4);
}

int main() {
  expect(WheelPwm::setWheels(100, 100), 100, 100, 100, 0, 0, 100);
  expect(WheelPwm::setWheels(-100, -100), -100, -100, 0, 100, 100, 0);
  expect(WheelPwm::setWheels(-100, 100), -100, 100, 100, 0, 100, 0);
  expect(WheelPwm::setWheels(100, -100), 100, -100, 0, 100, 0, 100);
  expect(WheelPwm::setWheels(0, 0), 0, 0, 0, 0, 0, 0);
  expect(WheelPwm::setWheels(255, -255), 100, -100, 0, 100, 0, 100);
  expect(WheelPwm::setWheels(100, 0, 255), 100, 0, 0, 0, 0, 255);
  expect(WheelPwm::setWheels(0, 100, 255), 0, 100, 255, 0, 0, 0);
  expect(WheelPwm::setWheels(-50, 50, 200), -50, 50, 100, 0, 100, 0);
}
