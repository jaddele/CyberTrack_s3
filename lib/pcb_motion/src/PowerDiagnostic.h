#pragma once
#include <stdint.h>

namespace cybertrack {
struct DiagnosticWheels { int left; int right; };

// One USB command arms one test. All timing uses unsigned subtraction.
class PowerDiagnostic {
 public:
  bool start(char command, uint32_t now) {
    if (active() || command < '1' || command > '4') return false;
    mode_ = command;
    start_ = now;
    running_ = true;
    return true;
  }
  void stop() { running_ = false; }
  bool active() const { return running_; }
  char mode() const { return mode_; }
  uint32_t elapsed(uint32_t now) const { return now - start_; }
  DiagnosticWheels update(uint32_t now, bool healthy) {
    if (!running_) return {0, 0};
    const uint32_t t = elapsed(now);
    if (!healthy || t >= 5000) { stop(); return {0, 0}; }
    if (t < 3000) return {0, 0};
    switch (mode_) {
      case '1': return {255, 0};
      case '2': return {0, 255};
      case '3': return {255, 255};
      case '4': return {255, t < 3200 ? 0 : 255};
    }
    stop();
    return {0, 0};
  }
 private:
  uint32_t start_ = 0;
  char mode_ = '0';
  bool running_ = false;
};
}
