#include <cassert>
#include <cstdint>
#include <limits>

#include "MotionController.h"

using cybertrack::MotionController;
using cybertrack::MotionDirection;
using cybertrack::WheelOutput;

static void expectOutput(const WheelOutput &actual, int16_t left, int16_t right) {
  assert(actual.leftPwm == left);
  assert(actual.rightPwm == right);
}

int main() {
  MotionController motion;
  expectOutput(motion.update(0), 0, 0);  // Disconnected startup is safe.

  motion.setConnected(true, 0);
  assert(motion.submit(MotionDirection::Forward, 1, 10));
  expectOutput(motion.update(10), 85, 85);

  assert(motion.submit(MotionDirection::Reverse, 2, 20));
  expectOutput(motion.update(20), -170, -170);

  assert(motion.submit(MotionDirection::Left, 3, 30));
  expectOutput(motion.update(30), -255, 255);

  assert(motion.submit(MotionDirection::Right, 1, 40));
  expectOutput(motion.update(40), 85, -85);

  assert(!motion.submit(MotionDirection::Forward, 0, 50));
  assert(!motion.submit(MotionDirection::Forward, 4, 50));
  expectOutput(motion.update(50), 85, -85);  // Invalid commands do not replace a valid one.

  assert(motion.submit(MotionDirection::Stop, 0, 60));
  expectOutput(motion.update(60), 0, 0);

  assert(motion.submit(MotionDirection::Forward, 2, 100));
  expectOutput(motion.update(849), 170, 170);  // 749 ms is still valid.
  expectOutput(motion.update(850), 0, 0);      // 750 ms expires the command.

  assert(motion.submit(MotionDirection::Forward, 1, 1000));
  motion.setConnected(false, 1001);
  expectOutput(motion.update(1001), 0, 0);  // Disconnect stops immediately.

  motion.setConnected(true, std::numeric_limits<uint32_t>::max() - 100);
  assert(motion.submit(MotionDirection::Forward, 1,
                       std::numeric_limits<uint32_t>::max() - 100));
  expectOutput(motion.update(648), 85, 85);  // 749 ms across uint32 rollover.
  expectOutput(motion.update(649), 0, 0);    // 750 ms across uint32 rollover.
}
