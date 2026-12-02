#include <cassert>
#include <cstddef>
#include <cstdint>

#include "BleCommandParser.h"

using cybertrack::MotionDirection;

static void expectCommand(const char *text, std::size_t length,
                          MotionDirection expectedDirection,
                          uint8_t expectedSpeed) {
  MotionDirection direction = MotionDirection::Stop;
  uint8_t speed = 0;
  assert(cybertrack::parseBleCommand(text, length, direction, speed));
  assert(direction == expectedDirection);
  assert(speed == expectedSpeed);
}

static void expectInvalid(const char *text, std::size_t length) {
  MotionDirection direction = MotionDirection::Forward;
  uint8_t speed = 3;
  assert(!cybertrack::parseBleCommand(text, length, direction, speed));
  assert(direction == MotionDirection::Forward);  // Rejection does not alter outputs.
  assert(speed == 3);
}

int main() {
  expectCommand("F1", 2, MotionDirection::Forward, 1);
  expectCommand("B2", 2, MotionDirection::Reverse, 2);
  expectCommand("L3", 2, MotionDirection::Left, 3);
  expectCommand("R1", 2, MotionDirection::Right, 1);
  expectCommand("S", 1, MotionDirection::Stop, 0);

  expectInvalid("", 0);
  expectInvalid("F0", 2);
  expectInvalid("R4", 2);
  expectInvalid("Forward", 7);
  expectInvalid("s", 1);
  expectInvalid("F1\n", 3);
}
