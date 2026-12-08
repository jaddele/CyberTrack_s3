#pragma once

#include "PcbMotionLogic.h"

namespace cybertrack {

// PCB-only TB6612FNG + MCP23008 backend. Wire must already be initialized by
// the caller on SDA GPIO3 / SCL GPIO4; this class never calls Wire.begin().
// Single-owner API: call from one task. tick() must run regularly for timeout.
class PcbMotion : private PcbMotionIo {
 public:
  PcbMotion() : controller_(*this) {}
  PcbMotion(const PcbMotion &) = delete;
  PcbMotion &operator=(const PcbMotion &) = delete;
  bool begin(PcbMotionConfig config = {}) { return controller_.begin(config); }
  bool setWheels(int left, int right);
  bool setWheels(int left, int right, uint32_t now) {
    return controller_.setWheels(left, right, now);
  }
  bool setBenchWheel(int left, int right, uint32_t now) {
    return controller_.setBenchWheel(left, right, now);
  }
  void stop() { controller_.stop(); }
  void tick(uint32_t now) { controller_.tick(now); }
  const PcbMotionStatus &status() const { return controller_.status(); }

 private:
  bool beginPwm() override;
  void pwm(uint8_t left, uint8_t right) override;
  uint8_t writeRegister(uint8_t reg, uint8_t value) override;

  bool pins_owned_ = false;
  bool left_pwm_ready_ = false;
  bool right_pwm_ready_ = false;
  PcbMotionController controller_;
};

} // namespace cybertrack
