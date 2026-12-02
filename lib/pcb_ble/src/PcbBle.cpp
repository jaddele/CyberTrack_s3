#include "PcbBle.h"

#include <Arduino.h>
#include <BLEAdvertising.h>
#include <BLEService.h>
#include <string>

namespace cybertrack {

bool PcbBle::begin() {
  if (ready_) return true;
  BLEDevice::init(kDeviceName);
  BLEServer *server = BLEDevice::createServer();
  if (server == nullptr) return false;
  server->setCallbacks(this);
  BLEService *service = server->createService(kServiceUuid);
  if (service == nullptr) return false;
  BLECharacteristic *characteristic = service->createCharacteristic(
      kCommandCharacteristicUuid,
      BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR);
  if (characteristic == nullptr) return false;
  characteristic->setCallbacks(this);
  service->start();
  BLEAdvertising *advertising = BLEDevice::getAdvertising();
  if (advertising == nullptr) return false;
  advertising->addServiceUUID(kServiceUuid);
  advertising->setScanResponse(true);
  BLEDevice::startAdvertising();
  ready_ = true;
  return true;
}

void PcbBle::poll() {
  if (!ready_) return;
  portENTER_CRITICAL(&mutex_);
  const bool restart = advertisingRestartPending_ && !inbox_.connected();
  if (restart) advertisingRestartPending_ = false;
  portEXIT_CRITICAL(&mutex_);
  if (restart) BLEDevice::startAdvertising();
}

bool PcbBle::takeCommand(PcbBleCommand &command) {
  portENTER_CRITICAL(&mutex_);
  const bool available = inbox_.takeCommand(command);
  portEXIT_CRITICAL(&mutex_);
  return available;
}

bool PcbBle::connected() const {
  portENTER_CRITICAL(&mutex_);
  const bool result = inbox_.connected();
  portEXIT_CRITICAL(&mutex_);
  return result;
}

bool PcbBle::consumeDisconnect() {
  portENTER_CRITICAL(&mutex_);
  const bool result = inbox_.consumeDisconnect();
  portEXIT_CRITICAL(&mutex_);
  return result;
}

void PcbBle::onConnect(BLEServer *) {
  portENTER_CRITICAL(&mutex_);
  inbox_.onConnect();
  advertisingRestartPending_ = false;
  portEXIT_CRITICAL(&mutex_);
}

void PcbBle::onDisconnect(BLEServer *) {
  portENTER_CRITICAL(&mutex_);
  inbox_.onDisconnect();
  advertisingRestartPending_ = true;
  portEXIT_CRITICAL(&mutex_);
}

void PcbBle::onWrite(BLECharacteristic *characteristic) {
  // BLE owns this callback; copy its value locally before entering the lock.
  // No std::string/String crosses from callback task to application loop.
  const std::string value = characteristic->getValue();
  if (value.empty() || value.size() > 2) return;
  const uint32_t receivedAtMs = millis();
  portENTER_CRITICAL(&mutex_);
  inbox_.submit(value.data(), value.size(), receivedAtMs);
  portEXIT_CRITICAL(&mutex_);
}

}  // namespace cybertrack
