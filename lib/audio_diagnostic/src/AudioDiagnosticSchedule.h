#pragma once
#include <stdint.h>
namespace cybertrack {
class AudioDiagnosticSchedule {
 public:
  void begin(uint32_t now) { started_ = now; begun_ = true; }
  bool takeGreeting(uint32_t now, bool micReady, bool speakerReady) {
    if (!begun_ || requested_ || !micReady || !speakerReady ||
        static_cast<uint32_t>(now - started_) < 10000) return false;
    requested_ = true;
    return true;
  }
 private:
  uint32_t started_ = 0;
  bool begun_ = false;
  bool requested_ = false;
};
}
