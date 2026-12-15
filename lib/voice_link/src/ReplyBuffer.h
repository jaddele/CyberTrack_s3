#pragma once
#include <atomic>
#include <stdint.h>
#include <string.h>

namespace cybertrack {
// One producer (WebSocket), one consumer (application + I2S). Keep the
// PSRAM block immutable from publication until the speaker has drained it.
class ReplyBuffer {
 public:
  static constexpr uint32_t capacity = 12 * 16000 * 2;
  void begin(int16_t *storage) { samples_ = storage; }
  bool available() const { return samples_ != nullptr; }

  void newSession() {
    discard();
    lastStarted_ = 0;
  }

  void discard() {
    used_ = 0;
    receiving_ = false;
    State expected = Ready;
    state_.compare_exchange_strong(expected, Empty);
  }

  // Little endian header: transcript ID, byte offset, total PCM bytes.
  void receive(const char *packet, size_t size, uint32_t latest, uint32_t now) {
    if (!available() || state_.load() != Empty || size <= 12 || size > 2060 || size % 2) return;
    uint32_t h[3];
    memcpy(h, packet, 12);
    const uint32_t count = size - 12;
    if (!h[0] || h[0] != latest || !h[2] || h[2] > capacity || h[2] % 2) return;
    if (h[1] == 0) {
      if (latest <= lastStarted_) return;
      lastStarted_ = latest;
      receiving_ = true;
      id_ = latest;
      used_ = 0;
      total_ = h[2];
      started_ = now;
    }
    if (!receiving_ || id_ != latest || h[1] != used_ || h[2] != total_ ||
        count > total_ - used_ || now - started_ > 6000) return;
    memcpy(reinterpret_cast<uint8_t *>(samples_) + used_, packet + 12, count);
    used_ += count;
    if (used_ == total_) {
      receiving_ = false;
      state_.store(Ready);
    }
  }

  const int16_t *take(uint32_t &count, uint32_t &id) {
    State expected = Ready;
    if (!state_.compare_exchange_strong(expected, Playing)) return nullptr;
    count = total_ / 2;
    id = id_;
    return samples_;
  }
  void release() { state_.store(Empty); }

 private:
  enum State : uint32_t { Empty, Ready, Playing };
  std::atomic<State> state_{Empty};
  int16_t *samples_ = nullptr;
  uint32_t lastStarted_ = 0;
  bool receiving_ = false;
  uint32_t used_ = 0, total_ = 0, id_ = 0, started_ = 0;
};
}  // namespace cybertrack
