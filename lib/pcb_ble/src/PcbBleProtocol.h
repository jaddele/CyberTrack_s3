#pragma once

#include <stddef.h>
#include <stdint.h>

namespace cybertrack {

enum class PcbBleCommandType : uint8_t { Drive, Stop, Disconnect };

struct PcbBleCommand {
  PcbBleCommandType type = PcbBleCommandType::Stop;
  int16_t left = 0;
  int16_t right = 0;
  uint32_t receivedAtMs = 0;
};

// Exact, case-sensitive legacy packets only; invalid input leaves output intact.
bool parsePcbBleCommand(const char *data, size_t length, PcbBleCommand &command);

// Pure mailbox model. The adapter serializes every access with a critical section.
class PcbBleInbox {
 public:
  static constexpr size_t kCapacity = 8;

  void onConnect();
  void onDisconnect();
  bool submit(const char *data, size_t length, uint32_t receivedAtMs);
  bool takeCommand(PcbBleCommand &command);
  bool connected() const { return connected_; }
  bool consumeDisconnect();

 private:
  PcbBleCommand queue_[kCapacity]{};
  size_t head_ = 0;
  size_t size_ = 0;
  bool connected_ = false;
  bool disconnectEventPending_ = false;
  bool disconnectNoticePending_ = false;
  bool stopPending_ = false;
  uint32_t stopAtMs_ = 0;
};

}  // namespace cybertrack
