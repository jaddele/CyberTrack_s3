#include "BringupSequence.h"

#include <cassert>
#include <cstdint>
#include <cstring>

using cybertrack::BringupSequence;
using cybertrack::TestPhase;
using cybertrack::WheelRequest;

static void expect(WheelRequest actual, int8_t left, int8_t right) {
  assert(actual.left == left);
  assert(actual.right == right);
}

int main() {
  BringupSequence fiveSeconds(5000);
  fiveSeconds.begin(0);
  assert(fiveSeconds.remainingSeconds(0) == 5);
  expect(fiveSeconds.update(4999, true), 0, 0);
  expect(fiveSeconds.update(5000, true), 100, 100);
  const uint32_t transitionTimes[] = {5000, 10000, 11000, 16000, 17000, 22000, 23000};
  for (unsigned stopAt = 0; stopAt < 7; ++stopAt) {
    BringupSequence stopping(5000);
    stopping.begin(0);
    for (unsigned i = 0; i <= stopAt; ++i) stopping.update(transitionTimes[i], true);
    expect(stopping.update(transitionTimes[stopAt] + 1, false), 0, 0);
    assert(stopping.phase() == TestPhase::Fault);
    expect(stopping.update(transitionTimes[stopAt] + 5000, true), 0, 0);
    assert(stopping.phase() == TestPhase::Fault);
  }
  BringupSequence sequence;
  expect(sequence.update(0, true), 0, 0);
  sequence.begin(1000);
  assert(sequence.phase() == TestPhase::Countdown);
  assert(sequence.remainingSeconds(1000) == 3);
  expect(sequence.update(3999, true), 0, 0);
  expect(sequence.update(4000, true), 100, 100);
  assert(sequence.remainingSeconds(4000) == 5);
  expect(sequence.update(8999, true), 100, 100);
  expect(sequence.update(9000, true), 0, 0);
  expect(sequence.update(10000, true), -100, -100);
  expect(sequence.update(15000, true), 0, 0);
  expect(sequence.update(16000, true), -100, 100);  // In-place left.
  expect(sequence.update(21000, true), 0, 0);
  expect(sequence.update(22000, true), 100, -100);  // In-place right.
  expect(sequence.update(27000, true), 0, 0);
  assert(sequence.phase() == TestPhase::Greeting);
  assert(sequence.takeGreetingRequest());
  assert(!sequence.takeGreetingRequest());
  sequence.markGreetingComplete();
  expect(sequence.update(27001, true), 0, 0);
  assert(sequence.phase() == TestPhase::Listening);
  sequence.begin(27002);
  expect(sequence.update(27002, true), 0, 0);
  assert(sequence.phase() == TestPhase::Listening);
  expect(sequence.update(27002, false), 0, 0);
  assert(sequence.phase() == TestPhase::Fault);

  BringupSequence greetingFailure;
  greetingFailure.begin(0);
  expect(greetingFailure.update(3000, true), 100, 100);
  expect(greetingFailure.update(8000, true), 0, 0);
  expect(greetingFailure.update(9000, true), -100, -100);
  expect(greetingFailure.update(14000, true), 0, 0);
  expect(greetingFailure.update(15000, true), -100, 100);
  expect(greetingFailure.update(20000, true), 0, 0);
  expect(greetingFailure.update(21000, true), 100, -100);
  expect(greetingFailure.update(26000, true), 0, 0);
  assert(greetingFailure.phase() == TestPhase::Greeting);
  greetingFailure.markGreetingFailed();
  expect(greetingFailure.update(26001, true), 0, 0);
  assert(greetingFailure.phase() == TestPhase::Fault);

  BringupSequence interrupted;
  interrupted.begin(0);
  expect(interrupted.update(1000, false), 0, 0);
  assert(interrupted.phase() == TestPhase::Fault);
  expect(interrupted.update(50000, true), 0, 0);
  assert(interrupted.phase() == TestPhase::Fault);

  BringupSequence activeLoss;
  activeLoss.begin(0);
  expect(activeLoss.update(3000, true), 100, 100);
  expect(activeLoss.update(3200, false), 0, 0);
  assert(activeLoss.phase() == TestPhase::Fault);
  expect(activeLoss.update(10000, true), 0, 0);
  assert(activeLoss.phase() == TestPhase::Fault);

  BringupSequence rollover;
  rollover.begin(0xFFFFFF00u);
  expect(rollover.update(0x00000AB8u, true), 100, 100);
  expect(rollover.update(0x00001E40u, true), 0, 0);
  assert(std::strcmp(rollover.status(), "STOP: 1s") == 0);
}
