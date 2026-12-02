#include "PcbBleProtocol.h"

namespace cybertrack {

bool parsePcbBleCommand(const char *data, size_t length, PcbBleCommand &command) {
  if (data == nullptr || length == 0 || length > 2) return false;
  if (length == 1 && data[0] == 'S') {
    command = {};
    return true;
  }
  if (length != 2 || data[1] < '1' || data[1] > '3') return false;

  const int16_t speed = static_cast<int16_t>((data[1] - '0') * 85);
  PcbBleCommand parsed;
  parsed.type = PcbBleCommandType::Drive;
  switch (data[0]) {
    case 'F': parsed.left = speed; parsed.right = speed; break;
    case 'B': parsed.left = -speed; parsed.right = -speed; break;
    case 'L': parsed.left = -speed; parsed.right = speed; break;
    case 'R': parsed.left = speed; parsed.right = -speed; break;
    default: return false;
  }
  command = parsed;
  return true;
}

void PcbBleInbox::onConnect() {
  connected_ = true;
  head_ = size_ = 0;
  // A reconnect must never acknowledge an earlier disconnect or safety stop.
}

void PcbBleInbox::onDisconnect() {
  connected_ = false;
  head_ = size_ = 0;
  stopPending_ = false;
  disconnectEventPending_ = true;
  disconnectNoticePending_ = true;
}

bool PcbBleInbox::submit(const char *data, size_t length, uint32_t receivedAtMs) {
  PcbBleCommand command;
  if (!parsePcbBleCommand(data, length, command)) return false;
  if (!connected_ || disconnectEventPending_ || stopPending_) return false;
  command.receivedAtMs = receivedAtMs;
  if (command.type == PcbBleCommandType::Stop || size_ == kCapacity) {
    // Stop and overflow flush stale movement and latch a stop before accepting
    // further drive requests. A full queue can therefore never lose a stop.
    head_ = size_ = 0;
    stopPending_ = true;
    stopAtMs_ = receivedAtMs;
    return command.type == PcbBleCommandType::Stop;
  }
  queue_[(head_ + size_) % kCapacity] = command;
  ++size_;
  return true;
}

bool PcbBleInbox::takeCommand(PcbBleCommand &command) {
  if (disconnectEventPending_) {
    disconnectEventPending_ = false;
    command = {};
    command.type = PcbBleCommandType::Disconnect;
    return true;
  }
  if (stopPending_) {
    stopPending_ = false;
    command = {};
    command.receivedAtMs = stopAtMs_;
    return true;
  }
  if (!connected_ || size_ == 0) return false;
  command = queue_[head_];
  head_ = (head_ + 1) % kCapacity;
  --size_;
  return true;
}

bool PcbBleInbox::consumeDisconnect() {
  const bool pending = disconnectNoticePending_;
  disconnectNoticePending_ = false;
  return pending;
}

}  // namespace cybertrack
