#include "BleRemote.h"

#include <Arduino.h>
#include <string>

#include "BLEAdvertising.h"
#include "BLECharacteristic.h"
#include "BLEService.h"
#include "BleCommandParser.h"

namespace cybertrack {

const char *BleRemote::kServiceUuid = "7b6a0001-75e8-4d21-a29e-2c6f8d0b0001";
const char *BleRemote::kCommandCharacteristicUuid =
    "7b6a0001-75e8-4d21-a29e-2c6f8d0b0002";

BleRemote::BleRemote(MotionController &motionController)
    : motionController_(motionController),
      server_(0),
      commandQueue_(0),
      connected_(false),
      disconnectPending_(false),
      appliedConnectionState_(false) {}

bool BleRemote::begin() {
  commandQueue_ = xQueueCreate(8, sizeof(QueuedCommand));
  if (commandQueue_ == 0) {
    return false;
  }

  BLEDevice::init("CyberTrack-S3");
  server_ = BLEDevice::createServer();
  if (server_ == 0) {
    return false;
  }
  server_->setCallbacks(this);

  BLEService *service = server_->createService(kServiceUuid);
  if (service == 0) {
    return false;
  }

  BLECharacteristic *commandCharacteristic = service->createCharacteristic(
      kCommandCharacteristicUuid,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  if (commandCharacteristic == 0) {
    return false;
  }
  commandCharacteristic->setCallbacks(this);

  service->start();
  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  advertising->addServiceUUID(kServiceUuid);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  return true;
}

void BleRemote::poll(uint32_t nowMs) {
  if (disconnectPending_.exchange(false)) {
    QueuedCommand discarded;
    while (xQueueReceive(commandQueue_, &discarded, 0) == pdTRUE) {
    }
    motionController_.setConnected(false, nowMs);
    appliedConnectionState_ = false;
  }

  const bool isConnected = connected_.load();
  if (isConnected != appliedConnectionState_) {
    motionController_.setConnected(isConnected, nowMs);
    appliedConnectionState_ = isConnected;
  }

  if (!isConnected) {
    QueuedCommand discarded;
    while (xQueueReceive(commandQueue_, &discarded, 0) == pdTRUE) {
    }
    return;
  }

  QueuedCommand command;
  while (xQueueReceive(commandQueue_, &command, 0) == pdTRUE) {
    motionController_.submit(command.direction, command.speedLevel,
                             command.receivedAtMs);
  }
}

void BleRemote::onConnect(BLEServer *server) {
  (void)server;
  connected_.store(true);
}

void BleRemote::onDisconnect(BLEServer *server) {
  connected_.store(false);
  disconnectPending_.store(true);
  BLEDevice::startAdvertising();
  (void)server;
}

void BleRemote::onWrite(BLECharacteristic *characteristic) {
  const std::string value = characteristic->getValue();
  QueuedCommand command;
  if (parseBleCommand(value.data(), value.size(), command.direction,
                      command.speedLevel)) {
    command.receivedAtMs = millis();
    xQueueSend(commandQueue_, &command, 0);
  }
}

}  // namespace cybertrack
