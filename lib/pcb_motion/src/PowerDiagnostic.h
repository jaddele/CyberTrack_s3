#pragma once
#include <stdint.h>

namespace cybertrack {
struct DiagnosticWheels { int left; int right; };

// One USB command arms one test. All timing uses unsigned subtraction.
class PowerDiagnostic {
 public:
  static constexpr uint32_t kCountdownMs = 3000;
  bool start(char command, uint32_t now) {
    if (active()) return false;
    switch (command) {
      case '1': wheels_ = {255, 0}; break;
      case '2': wheels_ = {0, 255}; break;
      case '3': case '4': wheels_ = {255, 255}; break;
      case 'g': wheels_ = {-255, 0}; break;
      case 'h': wheels_ = {0, -255}; break;
      default: {
        const char lower = command >= 'A' && command <= 'F' ? command + ('a' - 'A') : command;
        if (lower < 'a' || lower > 'f') return false;
        const int duty = ((lower - 'a') % 3 + 1) * 85;
        wheels_ = lower <= 'c' ? DiagnosticWheels{duty, 0} : DiagnosticWheels{0, duty};
      }
    }
    runMs_ = command >= '1' && command <= '4' ? 2000 :
             command >= 'A' && command <= 'F' ? 5000 : 650;
    mode_ = command;
    start_ = now;
    running_ = true;
    return true;
  }
  void stop() { running_ = false; }
  bool active() const { return running_; }
  char mode() const { return mode_; }
  uint32_t elapsed(uint32_t now) const { return now - start_; }
  uint32_t runMs() const { return runMs_; }
  DiagnosticWheels target() const { return wheels_; }
  DiagnosticWheels update(uint32_t now, bool healthy) {
    if (!running_) return {0, 0};
    const uint32_t t = elapsed(now);
    if (!healthy || t >= kCountdownMs + runMs_) { stop(); return {0, 0}; }
    if (t < kCountdownMs) return {0, 0};
    if (mode_ == '4' && t < kCountdownMs + 200) return {255, 0};
    return wheels_;
  }
 private:
  uint32_t start_ = 0;
  uint32_t runMs_ = 0;
  DiagnosticWheels wheels_{0, 0};
  char mode_ = '0';
  bool running_ = false;
};
}
