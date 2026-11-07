#pragma once

#include <atomic>

#include "BLEDevice.h"
#include "MotionController.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace cybertrack {

class BleRemote : public BLEServerCallbacks,
                  public BLECharacteristicCallbacks {
 public:
  static const char *kServiceUuid;
  static const char *kCommandCharacteristicUuid;

  explicit BleRemote(MotionController &motionController);
  bool begin();
  void poll(uint32_t nowMs);

  void onConnect(BLEServer *server) override;
  void onDisconnect(BLEServer *server) override;
  void onWrite(BLECharacteristic *characteristic) override;

 private:
  struct QueuedCommand {
    MotionDirection direction;
    uint8_t speedLevel;
    uint32_t receivedAtMs;
  };

  MotionController &motionController_;
  BLEServer *server_;
  QueueHandle_t commandQueue_;
  std::atomic<bool> connected_;
  std::atomic<bool> disconnectPending_;
  bool appliedConnectionState_;
};

}  // namespace cybertrack
