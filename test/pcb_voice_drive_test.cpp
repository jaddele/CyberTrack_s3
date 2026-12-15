#include "PcbMotionLogic.h"
#include "PcbVoiceDrive.h"
#include "ReplyBuffer.h"
#include <cassert>
#include <cstdio>

using namespace cybertrack;

struct Board : PcbMotionIo {
  bool beginPwm() override { return true; }
  void pwm(uint8_t, uint8_t) override {}
  uint8_t writeRegister(uint8_t, uint8_t) override { return 0; }
};

void replyPackets() {
  ReplyBuffer buffer;
  int16_t storage[4]{};
  uint32_t id, count;
  uint32_t packet[4] = {1, 0, 8, 0x00020001};
  auto feed = [&](uint32_t latest, uint32_t now) {
    buffer.receive(reinterpret_cast<char *>(packet), sizeof(packet), latest, now);
  };
  buffer.begin(storage);
  feed(2, 0); // old reply
  packet[1] = 4;
  feed(1, 5); // missing start
  assert(!buffer.take(count, id));
  packet[1] = 0;
  feed(1, 10);
  assert(!buffer.take(count, id));
  packet[1] = 4;
  packet[3] = 0x00040003;
  feed(1, 30);
  assert(buffer.take(count, id) == storage && count == 4 && id == 1);
  assert(storage[0] == 1 && storage[3] == 4);
  packet[0] = 2; packet[1] = 0; packet[2] = 4;
  feed(2, 40); // I2S still owns storage
  assert(storage[0] == 1);
  buffer.release();
  packet[0] = 1;
  feed(1, 45); // replay
  assert(!buffer.take(count, id));
  packet[0] = 2; packet[2] = ReplyBuffer::capacity + 2;
  feed(2, 50);
  packet[2] = 8;
  feed(2, 60);
  packet[1] = 4;
  feed(2, 7000); // stale
  assert(!buffer.take(count, id));
  buffer.newSession();
  packet[0] = 1; packet[1] = 0; packet[2] = 4;
  feed(1, 7050);
  buffer.discard();
  assert(!buffer.take(count, id));
  packet[0] = 2;
  feed(2, 7100);
  assert(buffer.take(count, id) && id == 2 && count == 2);
}
void staggeredStart() {
  Board board;
  PcbMotionController motor(board);
  assert(motor.begin());
  PcbVoiceDrive drive(true);
  auto step = [&](uint32_t now, VoiceRequest request = {}, bool ready = true) {
    motor.tick(now);
    drive.update(motor, now, ready, 255, request);
  };
  auto wheels = [&](int left, int right) {
    assert(motor.status().left == left && motor.status().right == right);
  };
  step(100, {}, false);
  step(2000, {'F', 1000, 500, 1900, 12});
  wheels(255, 0);
  step(2199); wheels(255, 0);
  step(2200); wheels(255, 255);
  for (uint32_t t = 2300; t < 3000; t += 100) step(t);
  step(3000); wheels(0, 0); assert(drive.completedId() == 12);
  step(5000, {'B', 1000, 3200, 4900}); wheels(-255, 0);
  step(5100, {'S', 0, 1, 2}); wheels(0, 0);
  step(5200); wheels(0, 0);
  step(7000, {'F', 1000, 5400, 6900}); wheels(255, 0);
  step(7050, {}, false); wheels(0, 0);
  step(9000, {'L', 1000, 7500, 8900}); wheels(-255, 255);
  step(9100, {'S', 0, 1, 2}); wheels(0, 0);
  step(UINT32_MAX - 2000, {}, false);
  step(UINT32_MAX - 99, {'F', 1000, UINT32_MAX - 1800, UINT32_MAX - 200});
  wheels(255, 0);
  step(99); wheels(255, 0);
  step(100); wheels(255, 255);
}
int main() {
  replyPackets();
  staggeredStart();
  Board board;
  PcbMotionController motor(board);
  assert(motor.begin());
  PcbVoiceDrive drive;
  auto step = [&](uint32_t now, VoiceRequest request = {}, bool ready = true, int duty = 80) {
    motor.tick(now);
    drive.update(motor, now, ready, duty, request);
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
  step(10200, {'B', 3000, 8800, 10000, 7});
  wheels(-80, -80);
  step(10300, {'S', 0, 1, 2});
  assert(!drive.completedId());
  wheels(0, 0);
  step(12500, {'R', 2000, 10500, 12000});
  wheels(80, -80);
  step(13250); // after motor watchdog, don't restart
  wheels(0, 0);
  // Replay M08's four bench commands at the actual duty with no hardware.
  auto benchMove = [&](uint32_t start, char action, int left, int right) {
    step(start, {action, 1000, start - 1500, start - 400, 8}, true, 255);
    wheels(left, right);
    for (uint32_t dt = 100; dt < 1000; dt += 100) {
      step(start + dt, {}, true, 255);
      wheels(left, right);
    }
    step(start + 999, {}, true, 255);
    wheels(left, right);
    step(start + 1000, {}, true, 255);
    assert(drive.completedId() == 8);
    wheels(0, 0);
    step(start + 1500, {}, true, 255);
    assert(!drive.completedId());
    wheels(0, 0);
  };
  benchMove(16000, 'F', 255, 255);
  benchMove(19000, 'L', -255, 255);
  benchMove(22000, 'R', 255, -255);
  benchMove(25000, 'B', -255, -255);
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
