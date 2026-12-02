#include "PcbMotion.h"

#include <Arduino.h>
#include <Wire.h>

namespace cybertrack {
namespace {
constexpr uint8_t kPwmBLeftPin = 1;  // XIAO D0
constexpr uint8_t kPwmARightPin = 2; // XIAO D1
constexpr uint8_t kPwmBLeftChannel = 4;
constexpr uint8_t kPwmARightChannel = 5;
constexpr uint32_t kPwmHz = 10000;
constexpr uint8_t kPwmBits = 8;
constexpr uint8_t kMcpAddress = 0x20;
// ESP32 Arduino 2.x: 4/5 share timer2. Avoid channel0/timer0 used by camera.
}

bool PcbMotion::beginPwm() {
  // On a second begin, first remove power using existing LEDC assignments.
  pwm(0, 0);
  digitalWrite(kPwmBLeftPin, LOW);
  digitalWrite(kPwmARightPin, LOW);
  pinMode(kPwmBLeftPin, OUTPUT);
  pinMode(kPwmARightPin, OUTPUT);
  pins_owned_ = true;
  if (ledcSetup(kPwmBLeftChannel, kPwmHz, kPwmBits) == 0) return false;
  left_pwm_ready_ = true;
  ledcWrite(kPwmBLeftChannel, 0);
  ledcAttachPin(kPwmBLeftPin, kPwmBLeftChannel);
  if (ledcSetup(kPwmARightChannel, kPwmHz, kPwmBits) == 0) return false;
  right_pwm_ready_ = true;
  ledcWrite(kPwmARightChannel, 0);
  ledcAttachPin(kPwmARightPin, kPwmARightChannel);
  pwm(0, 0);
  return true;
}

void PcbMotion::pwm(uint8_t left, uint8_t right) {
  if (left_pwm_ready_) ledcWrite(kPwmBLeftChannel, left);
  else if (pins_owned_) digitalWrite(kPwmBLeftPin, LOW);
  if (right_pwm_ready_) ledcWrite(kPwmARightChannel, right);
  else if (pins_owned_) digitalWrite(kPwmARightPin, LOW);
}

uint8_t PcbMotion::writeRegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kMcpAddress);
  if (Wire.write(reg) != 1 || Wire.write(value) != 1) {
    // Flush the transaction, but report a local transmit-buffer error regardless.
    Wire.endTransmission();
    return 1;
  }
  return Wire.endTransmission();
}

bool PcbMotion::setWheels(int left, int right) {
  return controller_.setWheels(left, right, millis());
}

} // namespace cybertrack
