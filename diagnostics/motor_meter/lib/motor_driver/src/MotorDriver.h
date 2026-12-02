#pragma once
#include "MotorPulse.h"

namespace cybertrack {
// Four-input module adapter; does not assume an L298N chip or ENA/ENB pins.
class MotorDriver {
 public:
  bool begin();
  bool beginDigital();
  void apply(MotorPwm output);
  void applyDigital(MotorPwm output);
 private:
  bool ready_ = false;
  bool digitalMode_ = false;
};
}  // namespace cybertrack
