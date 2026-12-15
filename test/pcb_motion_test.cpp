#include "PcbMotionLogic.h"
#include <cassert>
#include <climits>
#include <cstdint>
#include <iostream>
#include <vector>
using namespace cybertrack;

struct Event { char kind; int a; int b; };
struct Board : PcbMotionIo {
  std::vector<Event> events;
  int writes = 0;
  int fail_write = -1;
  bool pwm_ok = true;
  bool disconnected = false;
  bool beginPwm() override { events.push_back({'B', 0, 0}); return pwm_ok; }
  void pwm(uint8_t left, uint8_t right) override { events.push_back({'P', left, right}); }
  uint8_t writeRegister(uint8_t reg, uint8_t value) override {
    events.push_back({'I', reg, value});
    return (++writes == fail_write || disconnected) ? 2 : 0;
  }
};

// Catches A/B swap, inversion before overflow-safe clamp, and wrong direction bits.
void mapping() {
  auto v = mapPcbWheels(100, 90);
  assert(v.left == 100 && v.right == 90 && v.directions == 0x05);
  v = mapPcbWheels(-20, -30);
  assert(v.left_pwm == 20 && v.right_pwm == 30 && v.directions == 0x0a);
  assert(mapPcbWheels(-20, 30).directions == 0x09);
  assert(mapPcbWheels(20, -30).directions == 0x06);
  v = mapPcbWheels(INT_MIN, INT_MAX);
  assert(v.left == -255 && v.right == 255 && v.left_pwm == 255 && v.right_pwm == 255);
  PcbMotionConfig config; config.invert_left = true;
  assert(mapPcbWheels(50, 50, config).directions == 0x09);
  config.invert_right = true;
  assert(mapPcbWheels(50, 50, config).directions == 0x0a);
  config.invert_left = false;
  assert(mapPcbWheels(50, 50, config).directions == 0x06);
  assert(mapPcbWheels(0, 0).directions == 0);
  v = mapPcbWheels(0, 12);
  assert(v.left_pwm == 0 && v.right_pwm == 12 && v.directions == 0x01);
  v = mapPcbWheels(-12, 0);
  assert(v.left_pwm == 12 && v.right_pwm == 0 && v.directions == 0x08);
}

// Catches energized initialization, high unused pins, and driving before an ACK.
void safe_begin_and_drive() {
  Board board; PcbMotionController motor(board);
  assert(!motor.setWheels(100, 100, 0));
  assert(!motor.status().healthy && motor.status().left == 0);
  assert(motor.begin());
  assert(board.events[1].kind == 'P' && board.events[1].a == 0);
  bool latched = false;
  for (const auto &event : board.events) {
    if (event.kind == 'I' && event.a == 0x0a && event.b == 0) latched = true;
    if (event.kind == 'I' && event.a == 0x00) assert(latched && event.b == 0);
  }
  board.events.clear();
  assert(motor.setWheels(500, -50, 20));
  assert(board.events.size() == 4);
  assert(board.events[0].kind == 'P' && board.events[0].a == 0 && board.events[0].b == 0);
  assert(board.events[1].kind == 'I' && board.events[1].b == 0x06);
  assert(board.events[2].kind == 'I' && board.events[2].b == 0x16);
  assert(board.events[3].kind == 'P' && board.events[3].a == 255 && board.events[3].b == 50);
  assert(motor.status().left == 255 && motor.status().right == -50);
  motor.stop();
  assert(board.events.back().kind == 'I' && board.events.back().b == 0);
  assert(motor.status().healthy && motor.status().left == 0 && motor.status().right == 0);
  assert(motor.setWheels(0, 0, 21));
  assert(board.events.back().b == 0);
}

// Catches clearing a fault on an ordinary command, and missing PWM shutdown on bus loss.
void fault_latches() {
  for (int failed = 1; failed <= 2; ++failed) {
    Board board; PcbMotionController motor(board); board.fail_write = failed;
    assert(!motor.begin());
    assert(!motor.status().healthy && motor.status().error == PcbMotionError::I2c);
    assert(!motor.setWheels(50, 50, 0));
    board.fail_write = -1;
    assert(motor.begin());
    assert(motor.status().healthy && motor.status().error == PcbMotionError::None);
  }
  for (int step = 1; step <= 2; ++step) {
    Board board; PcbMotionController motor(board); assert(motor.begin());
    assert(motor.setWheels(100, 100, 0));
    board.fail_write = board.writes + step;
    assert(!motor.setWheels(-100, -100, 1));
    assert(motor.status().left == 0 && motor.status().right == 0 && motor.status().i2c_error == 2);
    bool after_failure_pwm = false;
    for (const auto &event : board.events) if (event.kind == 'P') after_failure_pwm = event.a == 0 && event.b == 0;
    assert(after_failure_pwm);
    board.fail_write = -1;
    motor.stop();
    assert(!motor.status().healthy && !motor.setWheels(5, 5, 2));
    assert(motor.begin() && motor.setWheels(5, 5, 2));
  }
  Board board; PcbMotionController motor(board); board.pwm_ok = false;
  assert(!motor.begin() && motor.status().error == PcbMotionError::PwmSetup);
  assert(board.writes == 0 && !motor.setWheels(50, 50, 1));

  Board missing; PcbMotionController lost(missing); assert(lost.begin());
  assert(lost.setWheels(100, 100, 0));
  missing.disconnected = true;
  lost.stop();
  assert(!lost.status().healthy && lost.status().left == 0 && lost.status().right == 0);
  assert(!lost.begin() && !lost.setWheels(100, 100, 1));
  missing.disconnected = false;
  assert(!lost.setWheels(100, 100, 2));
  assert(lost.begin() && lost.setWheels(100, 100, 3));
}

// Catches expiry off-by-one and signed timestamp subtraction across millis wrap.
void timeout() {
  Board board; PcbMotionController motor(board); assert(motor.begin());
  const uint32_t start = UINT32_MAX - 100;
  assert(motor.setWheels(20, 20, start));
  motor.tick(start + 749); assert(motor.status().left == 20);
  motor.tick(start + 750); assert(motor.status().left == 0 && motor.status().healthy);
  assert(board.events.back().kind == 'I' && board.events.back().b == 0);
  assert(motor.setWheels(30, 30, 2000));
  assert(motor.setWheels(40, 40, 2600));
  motor.tick(2750); assert(motor.status().left == 40);
  motor.tick(3350); assert(motor.status().left == 0);
}

void bench_timeout() {
  Board board; PcbMotionController motor(board); assert(motor.begin());
  const uint32_t start = UINT32_MAX - 100;
  assert(!motor.setBenchWheel(255, 255, start));
  assert(motor.setBenchWheel(0, 255, start));
  motor.tick(start + 1999); assert(motor.status().right == 255);
  motor.tick(start + 2000); assert(motor.status().right == 0);
  assert(board.events.back().kind == 'I' && board.events.back().b == 0);
  // A subsequent ordinary request uses its own 750ms watchdog again.
  assert(motor.setWheels(80, 0, 2500));
  motor.tick(3250); assert(motor.status().left == 0);
}

// Catches repeating the one-shot, starting late after blocked loop, and readiness loss.
void demo_sequence() {
  StageSequence seq;
  seq.begin(100, false);
  assert(seq.update(10000, true).left == 0 && seq.done());
  StageSequence enabled;
  enabled.begin(UINT32_MAX - 100, true, 80);
  assert(enabled.update(4898, true).left == 0);
  assert(enabled.update(4899, true).left == 80);
  assert(enabled.update(6898, true).right == 80);
  assert(enabled.update(6899, true).left == 0 && enabled.done());
  assert(enabled.update(20000, true).left == 0);
  enabled.begin(21000, true, 80);
  assert(enabled.update(26000, true).left == 0); // begin cannot restart a completed instance.
  StageSequence fault; fault.begin(0, true);
  assert(fault.update(100, false).left == 0 && fault.fault());
  assert(fault.update(5000, true).left == 0);
  StageSequence late; late.begin(0, true);
  assert(late.update(9000, true).left == 0 && late.done());
  StageSequence moving_fault; moving_fault.begin(0, true);
  assert(moving_fault.update(5000, true).left == 80);
  assert(moving_fault.update(5001, false).left == 0 && moving_fault.fault());
  assert(moving_fault.update(5002, true).left == 0);
}
void continuous_full_power() {
  Board board; PcbMotionController motor(board);
  assert(motor.begin() && motor.setWheels(255, 255, 100));
  board.events.clear();
  for (int t = 300; t <= 1100; t += 200) {
    motor.tick(t);
    assert(motor.setWheels(255, 255, t));
  }
  assert(board.events.size() == 5);
  for (const auto &e : board.events)
    assert(e.kind == 'I' && e.a == 0x0a && e.b == 0x15);
  motor.tick(1849);
  assert(motor.status().left == 255);
  motor.tick(1850);
  assert(motor.status().left == 0);
  assert(motor.setWheels(-255, 255, 2000));
  board.disconnected = true;
  assert(!motor.setWheels(-255, 255, 2200));
  assert(!motor.status().healthy && motor.status().right == 0);
  const auto &pwm = board.events[board.events.size() - 2];
  assert(pwm.kind == 'P' && pwm.a == 0 && pwm.b == 0);
}
int main() {
  continuous_full_power();
  mapping(); safe_begin_and_drive(); fault_latches(); timeout(); bench_timeout(); demo_sequence();
  std::cout << "PCB motion: mapping, safe start, I2C faults, timeout, one-shot demo passed\n";
}
