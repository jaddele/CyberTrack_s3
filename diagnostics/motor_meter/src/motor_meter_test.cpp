#include <Arduino.h>
#include <stdio.h>

#include "Display.h"
#include "MotorDriver.h"
#include "MotorMeterSequence.h"

namespace {
cybertrack::Display display;
cybertrack::MotorDriver motorDriver;
cybertrack::MotorMeterSequence sequence;
const char *lastPhase = nullptr;
uint8_t lastSeconds = 255;
}

static void formatLevels(cybertrack::MotorPwm output, char *buffer,
                         size_t bufferSize) {
  snprintf(buffer, bufferSize, "IN1:%c IN2:%c  IN3:%c IN4:%c",
           output.in1 ? 'H' : 'L', output.in2 ? 'H' : 'L',
           output.in3 ? 'H' : 'L', output.in4 ? 'H' : 'L');
}

void setup() {
  // Configure all four inputs LOW before initializing the slower display.
  motorDriver.beginDigital();
  motorDriver.applyDigital({0, 0, 0, 0});
  display.begin();  // The display module retains the confirmed 180-degree rotation.
  sequence.begin(millis());
}

void loop() {
  const uint32_t now = millis();
  cybertrack::MotorPwm output = sequence.update(now);
  const char *phase = sequence.status();
  const uint8_t seconds = sequence.remainingSeconds(now);

  if (phase != lastPhase) {
    // A phase transition is always rendered with the motor inputs low.
    motorDriver.applyDigital({0, 0, 0, 0});
    char levels[40];
    formatLevels(output, levels, sizeof(levels));
    display.showMeterStatus(phase, sequence.measureTarget(), levels);
    lastPhase = phase;
    lastSeconds = 255;
    output = sequence.update(millis());
  }

  if (seconds != lastSeconds) {
    // This updates only the small timer area, not the whole screen.
    display.showMeterCountdown(seconds);
    lastSeconds = seconds;
  }

  motorDriver.applyDigital(output);
  delay(2);
}
