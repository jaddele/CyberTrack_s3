#pragma once

#include "MotionOutput.h"

namespace cybertrack {
class MotorDriver {
 public:
  bool begin();
  void apply(const MotorInputs &inputs);
  void stop();
  uint32_t pwmFrequencyReadback() const;
  uint32_t pwmDutyReadback(uint8_t inputIndex) const;

 private:
  bool ready_ = false;
};
}  // namespace cybertrack
