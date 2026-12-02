#pragma once
#include <stdint.h>

namespace cybertrack {
enum class MotorChannel : uint8_t { Right, Left };
enum class MotorDirection : uint8_t { Positive, Negative };
struct MotorPwm { uint8_t in1, in2, in3, in4; };

// Portable state: owns test duration/rest, independent of Serial, BLE and GPIO.
class MotorPulse {
 public:
  bool start(MotorChannel channel, MotorDirection direction, uint32_t nowMs);
  void stop(uint32_t nowMs);
  MotorPwm update(uint32_t nowMs);
  bool active() const { return active_; }

 private:
  bool active_ = false;
  bool resting_ = false;
  uint32_t startedAt_ = 0;
  uint32_t stoppedAt_ = 0;
  MotorPwm output_ = {0, 0, 0, 0};
};
}  // namespace cybertrack
