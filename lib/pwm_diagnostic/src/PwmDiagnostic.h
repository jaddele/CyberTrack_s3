#pragma once
#include <stdint.h>

namespace cybertrack {
struct DiagnosticStep { bool active; bool right; uint8_t duty; bool done; };
class PwmDiagnostic {
 public:
  void begin(uint32_t now);
  DiagnosticStep update(uint32_t now);
 private:
  uint32_t started_ = 0;
  uint8_t step_ = 0;
  enum class Phase { Idle, Wait, Run, Rest, Done } phase_ = Phase::Idle;
};
}
