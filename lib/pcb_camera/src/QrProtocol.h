#pragma once
#include <cstddef>
#include <cstdint>

namespace pcb_camera {
enum class Status : uint8_t { initializing, scanning, notConnected, noQr, invalidId, ok, failure };

// Content rejection is a healthy camera/service exchange, never a drive input.
class ServiceHealth {
 public:
  void reply(Status value, uint32_t now) {
    confirmed_ = value == Status::ok || value == Status::noQr || value == Status::invalidId;
    if (confirmed_) last_ = now;
  }
  void disconnect() { confirmed_ = false; }
  bool ready(uint32_t now) const { return confirmed_ && static_cast<uint32_t>(now - last_) < 3500; }
 private:
  bool confirmed_ = false;
  uint32_t last_ = 0;
};
inline bool validIdentifier(const char* text, size_t length) {
  if (!text || length == 0 || length > 64) return false;
  for (size_t i = 0; i < length;) {
    const uint8_t first = static_cast<uint8_t>(text[i++]);
    if (first < 0x80) {
      if (!((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z') ||
            (first >= '0' && first <= '9') || first == '_' || first == '-' || first == '.')) return false;
      continue;
    }
    uint32_t point;
    unsigned remaining;
    if (first >= 0xC2 && first <= 0xDF) { point = first & 0x1F; remaining = 1; }
    else if (first >= 0xE0 && first <= 0xEF) { point = first & 0x0F; remaining = 2; }
    else if (first >= 0xF0 && first <= 0xF4) { point = first & 7; remaining = 3; }
    else return false;
    const unsigned count = remaining;
    if (i + count > length) return false;
    while (remaining--) {
      const uint8_t byte = static_cast<uint8_t>(text[i++]);
      if ((byte & 0xC0) != 0x80) return false;
      point = (point << 6) | (byte & 0x3F);
    }
    if ((count == 1 && point < 0x80) || (count == 2 && point < 0x800) ||
        (count == 3 && point < 0x10000) || point > 0x10FFFF ||
        (point >= 0xD800 && point <= 0xDFFF)) return false;
    // Match the service's short-ID use: CJK identifiers are allowed; arbitrary
    // non-ASCII punctuation/control characters never reach the display.
    if (!(point >= 0x3400 && point <= 0x9FFF)) return false;
  }
  return true;
}
inline bool replyIsCurrent(uint32_t expected, bool hasSequence, uint32_t actual) {
  return hasSequence && expected == actual;
}
}  // namespace pcb_camera
