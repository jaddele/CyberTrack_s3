#include "MotorDriver.h"

#include <Arduino.h>

namespace cybertrack {
namespace {
// Confirmed wiring: IN1=D3/GPIO4, IN2=D2/GPIO3,
// IN3=D1/GPIO2, IN4=D0/GPIO1.
const uint8_t kPins[] = {4, 3, 2, 1};
const uint8_t kPwmChannels[] = {0, 1, 2, 3};
const uint32_t kPwmFrequency = 10000;
const uint8_t kPwmResolution = 8;
}

bool MotorDriver::begin() {
  for (uint8_t pin : kPins) {
    digitalWrite(pin, LOW);
    pinMode(pin, OUTPUT);
  }
  for (uint8_t i = 0; i < 4; ++i) {
    if (ledcSetup(kPwmChannels[i], kPwmFrequency, kPwmResolution) == 0) {
      stop();
      return false;
    }
    ledcAttachPin(kPins[i], kPwmChannels[i]);
    ledcWrite(kPwmChannels[i], 0);
  }
  ready_ = true;
  stop();
  return true;
}

void MotorDriver::stop() {
  for (uint8_t channel : kPwmChannels) ledcWrite(channel, 0);
  for (uint8_t pin : kPins) digitalWrite(pin, LOW);
}

void MotorDriver::apply(const MotorInputs &requested) {
  if (!ready_) return;
  MotorInputs output = requested;
  if ((output.in1 && output.in2) || (output.in3 && output.in4)) {
    stop();
    return;
  }
  const uint8_t levels[] = {output.in1, output.in2, output.in3, output.in4};
  for (uint8_t i = 0; i < 4; ++i) {
    if (!levels[i]) ledcWrite(kPwmChannels[i], 0);
  }
  for (uint8_t i = 0; i < 4; ++i) {
    if (levels[i]) ledcWrite(kPwmChannels[i], levels[i]);
  }
}

uint32_t MotorDriver::pwmFrequencyReadback() const {
  for (uint8_t channel : kPwmChannels) {
    if (ledcRead(channel) > 0) return ledcReadFreq(channel);
  }
  return 0;
}

uint32_t MotorDriver::pwmDutyReadback(uint8_t inputIndex) const {
  if (inputIndex >= 4) return 0;
  return ledcRead(kPwmChannels[inputIndex]);
}
}  // namespace cybertrack
