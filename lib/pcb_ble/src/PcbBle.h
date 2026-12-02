#pragma once

#include "PcbBleProtocol.h"

#include <BLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

namespace cybertrack {

// Keep one instance alive for the BLE server lifetime. Loop APIs never drive
// motors: the application owns motor limits and the 750 ms command watchdog.
class PcbBle : private BLEServerCallbacks, private BLECharacteristicCallbacks {
 public:
  static constexpr const char *kDeviceName = "CyberTrack-S3";
  static constexpr const char *kServiceUuid =
      "7b6a0001-75e8-4d21-a29e-2c6f8d0b0001";
  static constexpr const char *kCommandCharacteristicUuid =
      "7b6a0001-75e8-4d21-a29e-2c6f8d0b0002";

  bool begin();
  void poll();
  bool takeCommand(PcbBleCommand &command);
  bool connected() const;
  bool consumeDisconnect();

 private:
  void onConnect(BLEServer *server) override;
  void onDisconnect(BLEServer *server) override;
  void onWrite(BLECharacteristic *characteristic) override;

  mutable portMUX_TYPE mutex_ = portMUX_INITIALIZER_UNLOCKED;
  PcbBleInbox inbox_;
  bool advertisingRestartPending_ = false;
  bool ready_ = false;
};

}  // namespace cybertrack
