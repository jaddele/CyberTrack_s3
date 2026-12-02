#include <Arduino.h>
#include <stdio.h>
#include "Display.h"
#include "MotorCompare.h"

namespace {
constexpr uint8_t pins[] = {4, 3, 2, 1};
cybertrack::Display screen;
cybertrack::MotorCompare sequence;
bool pwmAttached = false;
uint8_t attachedPin = 0;
bool ready = false;
int previousKey = -1;
uint32_t lastDisplay = 0;

void stopAll() {
  if (pwmAttached) {
    ledcWrite(0, 0);
    ledcDetachPin(attachedPin);
    pwmAttached = false;
  }
  for (uint8_t pin : pins) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); }
}
}
void setup() {
  stopAll();
  if (!screen.begin()) return;
  sequence.begin(millis());
  ready = true;
}
void loop() {
  if (!ready) { stopAll(); delay(10); return; }
  const uint32_t now = millis();
  const auto step = sequence.update(now);
  const int key = step.done ? 5 : step.active ? (step.right ? (step.pwm ? 1 : 0) : (step.pwm ? 3 : 2)) : 4;
  if (key != previousKey) {
    stopAll();
    if (step.active) {
      const uint8_t pin = step.right ? pins[0] : pins[3];
      if (step.pwm) {
        if (ledcSetup(0, 10000, 8) == 0) {
          ready = false;
          screen.showStartupError("PWM initialization failed");
          return;
        }
        ledcWrite(0, 0);
        ledcAttachPin(pin, 0);
        attachedPin = pin;
        pwmAttached = true;
        ledcWrite(0, 255);
      } else {
        digitalWrite(pin, HIGH);
      }
    }
    previousKey = key;
  }
  if (now - lastDisplay >= 100) {
    lastDisplay = now;
    char phase[48];
    if (step.done) snprintf(phase, sizeof(phase), "DONE - MOTORS STOPPED");
    else if (step.active) snprintf(phase, sizeof(phase), "%s %s 10 SEC", step.right ? "RIGHT" : "LEFT", step.pwm ? "PWM 255" : "GPIO HIGH");
    else snprintf(phase, sizeof(phase), "WAIT / REST - WHEELS UP");
    cybertrack::MotorDisplayStatus status = {};
    if (pwmAttached) {
      status.pwmFrequencyHz = ledcReadFreq(0);
      status.pwmDuty[step.right ? 0 : 3] = ledcRead(0);
    }
    screen.showMotorDiagnostic(phase, "GPIO vs PWM V1", status);
  }
  delay(2);
}
