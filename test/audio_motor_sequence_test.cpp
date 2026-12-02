#include <cassert>
#include <cstdint>
#include "AudioMotorSequence.h"
using cybertrack::AudioMotorSequence;
int main() {
  AudioMotorSequence s;
  assert(s.update(0, false).left == 0);
  assert(s.update(1, true).right == 0);
  assert(s.update(5000, true).right == 0);
  auto w = s.update(5001, true);
  assert(w.right == 100 && w.left == 0);
  w = s.update(6001, true); assert(w.right == 0 && w.left == 0);
  w = s.update(9001, true); assert(w.left == 100 && w.right == 0);
  w = s.update(10001, true); assert(!w.left && !w.right && s.done());
  assert(!s.update(20000, true).left);
  AudioMotorSequence broken;
  broken.update(0, true); broken.update(5000, true);
  w = broken.update(5001, false); assert(!w.left && !w.right && broken.fault());
  w = broken.update(6000, true); assert(!w.left && !w.right && broken.fault());
  AudioMotorSequence interruptedWait;
  interruptedWait.update(0, true);
  assert(interruptedWait.update(1, false).right == 0 && interruptedWait.fault());
  AudioMotorSequence interruptedRest;
  interruptedRest.update(0, true); interruptedRest.update(5000, true);
  interruptedRest.update(6000, true);
  assert(interruptedRest.update(6001, false).left == 0 && interruptedRest.fault());
  AudioMotorSequence interruptedLeft;
  interruptedLeft.update(0, true); interruptedLeft.update(5000, true);
  interruptedLeft.update(6000, true); interruptedLeft.update(9000, true);
  assert(interruptedLeft.update(9001, false).left == 0 && interruptedLeft.fault());
  AudioMotorSequence wrap;
  wrap.update(UINT32_MAX - 2500, true);
  assert(wrap.update(2499, true).right == 100);
}
