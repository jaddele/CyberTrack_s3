#include "PcbMotionLogic.h"
#include "PcbVoiceDrive.h"
#include <cassert>
#include <cstdio>

using namespace cybertrack;

struct Board : PcbMotionIo {
  bool beginPwm() override { return true; }
  void pwm(uint8_t, uint8_t) override {}
  uint8_t writeRegister(uint8_t, uint8_t) override { return 0; }
};

int main() {
  Board board;
  PcbMotionController motor(board);
  assert(motor.begin());
  PcbVoiceDrive drive;
  auto step = [&](uint32_t now, VoiceRequest request = {}, bool ready = true) {
    motor.tick(now);
    drive.update(motor, now, ready, 80, request);
  };
  auto wheels = [&](int left, int right) {
    assert(motor.status().left == left && motor.status().right == right);
  };
  step(1000, {}, false);
  step(1800, {'F', 1000, 900, 1700}); // started before greeting ended
  step(4100, {'F', 1000, 1100, 1600}); // inference too late
  step(4200, {'F', 5000, 2000, 4100});
  step(4300, {'X', 1000, 2000, 4100});
  step(4400, {'B', 1000, 2000, 4500}); // future time
  wheels(0, 0);
  step(4500, {'F', 2000, 2500, 4300});
  for (uint32_t t = 4600; t < 6500; t += 100) {
    step(t, {'R', 3000, 2500, 4300});
    wheels(80, 80);
  }
  step(6500);
  wheels(0, 0);
  step(7000, {'R', 1000, 5400, 6800}); // overlapping speech
  wheels(0, 0);
  step(8500, {'L', 3000, 6600, 8000});
  wheels(-80, 80);
  step(8600, {}, false); // BLE takeover, microphone failure or lost session
  wheels(0, 0);
  step(8700);
  wheels(0, 0);
  step(10200, {'B', 3000, 8800, 10000});
  wheels(-80, -80);
  step(10300, {'S', 0, 1, 2});
  wheels(0, 0);
  step(12500, {'R', 2000, 10500, 12000});
  wheels(80, -80);
  step(13250); // after motor watchdog, don't restart
  wheels(0, 0);
  step(UINT32_MAX - 2000, {}, false);
  step(UINT32_MAX - 99, {'F', 1000, UINT32_MAX - 1800, UINT32_MAX - 200});
  for (uint32_t t = 0; t < 900; t += 100) {
    step(t);
    wheels(80, 80);
  }
  step(900);
  wheels(0, 0);
  std::puts("PCB voice drive passed");
}
