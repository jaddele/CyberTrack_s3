#include "MotorDriver.h"
#include <Arduino.h>

namespace cybertrack {
namespace {
// User-confirmed IN1=D3, IN2=D2, IN3=D1, IN4=D0.
const uint8_t kPins[] = {4, 3, 2, 1};
}

bool MotorDriver::begin() {
  for (uint8_t pin : kPins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }
  for (uint8_t i = 0; i < 4; ++i) {
    if (ledcSetup(i, 10000, 8) == 0) {
      for (uint8_t j = 0; j < i; ++j) {
        ledcWrite(j, 0);
        ledcDetachPin(kPins[j]);
      }
      for (uint8_t pin : kPins) digitalWrite(pin, LOW);
      return false;
    }
    ledcWrite(i, 0);
    ledcAttachPin(kPins[i], i);
  }
  ready_ = true;
  digitalMode_ = false;
  return true;
}

bool MotorDriver::beginDigital() {
  for (uint8_t pin : kPins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }
  for (uint8_t pin : kPins) digitalWrite(pin, LOW);
  digitalMode_ = true;
  ready_ = true;
  return true;
}

void MotorDriver::apply(MotorPwm output) {
  if (!ready_ || digitalMode_) return;
  // Invalid pairs fail to 00 standby. Never command active braking (11).
  if ((output.in1 && output.in2) || (output.in3 && output.in4)) output = {0,0,0,0};
  const uint8_t duties[] = {output.in1, output.in2, output.in3, output.in4};
  // Lower inactive inputs before raising any active input.
  for (uint8_t i = 0; i < 4; ++i) if (!duties[i]) ledcWrite(i, 0);
  for (uint8_t i = 0; i < 4; ++i) if (duties[i]) ledcWrite(i, duties[i]);
}

void MotorDriver::applyDigital(MotorPwm output) {
  if (!ready_ || !digitalMode_) return;
  // Reject braking or malformed command pairs; fail safe to all-low.
  if ((output.in1 && output.in2) || (output.in3 && output.in4)) {
    output = {0, 0, 0, 0};
  }
  const uint8_t levels[] = {output.in1, output.in2, output.in3, output.in4};
  // Drop inactive inputs first, then raise the selected input.
  for (uint8_t i = 0; i < 4; ++i) if (!levels[i]) digitalWrite(kPins[i], LOW);
  for (uint8_t i = 0; i < 4; ++i) if (levels[i]) digitalWrite(kPins[i], HIGH);
}
}  // namespace cybertrack
