#pragma once
#include <Arduino.h>

// One module instance; call from the Arduino loop. Does not start Wi-Fi, own
// credentials, command motion, or reserve either audio I2S controller.
namespace pcb_camera {
enum class Status : uint8_t { initializing, scanning, notConnected, noQr, ok, failure };
struct Result {
  String id;  // UTF-8; maximum 64 bytes; empty unless status == ok.
  Status status = Status::initializing;
  uint32_t sequence = 0;
};
bool begin(const char* host, uint16_t port = 8766);
void poll();
bool takeResult(Result& result);
Status status();
bool serviceHealthy();  // Recent successful capture + matching PC reply, not just task creation.
const char* statusName(Status value);
}  // namespace pcb_camera
