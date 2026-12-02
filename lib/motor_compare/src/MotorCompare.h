#pragma once
#include <stdint.h>
namespace cybertrack {
struct CompareStep { bool active; bool right; bool pwm; bool done; };
class MotorCompare {
 public:
  void begin(uint32_t now);
  CompareStep update(uint32_t now);
 private:
  uint32_t started_ = 0;
  uint8_t step_ = 0;
  enum class Phase { Idle, Wait, Run, Rest, Done } phase_ = Phase::Idle;
};
}
