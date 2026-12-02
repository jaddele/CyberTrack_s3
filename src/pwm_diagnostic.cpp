#include <Arduino.h>
#include <stdio.h>
#include "Display.h"
#include "MotorDriver.h"
#include "PwmDiagnostic.h"

namespace {
cybertrack::Display screen;
cybertrack::MotorDriver motor;
cybertrack::PwmDiagnostic sequence;
bool ready = false;
uint32_t lastUpdate = 0;
}
void setup() {
  const bool motorReady = motor.begin();
  const bool displayReady = screen.begin();
  if (!motorReady || !displayReady) {
    motor.stop();
    if (displayReady) screen.showStartupError("Motor initialization failed");
    return;
  }
  sequence.begin(millis());
  ready = true;
}
void loop() {
  if (!ready) { motor.stop(); delay(10); return; }
  const uint32_t now = millis();
  const auto step = sequence.update(now);
  cybertrack::MotorInputs inputs = {};
  if (step.active) {
    if (step.right) inputs.in1 = step.duty;
    else inputs.in4 = step.duty;
  }
  motor.apply(inputs);
  if (now - lastUpdate >= 100) {
    lastUpdate = now;
    char phase[48];
    if (step.done) snprintf(phase, sizeof(phase), "DONE - MOTORS STOPPED");
    else if (step.active) snprintf(phase, sizeof(phase), "%s PWM %u/255", step.right ? "RIGHT" : "LEFT", step.duty);
    else snprintf(phase, sizeof(phase), "WAIT / REST - WHEELS UP");
    cybertrack::MotorDisplayStatus status = {};
    status.pwmFrequencyHz = motor.pwmFrequencyReadback();
    for (uint8_t i = 0; i < 4; ++i) status.pwmDuty[i] = motor.pwmDutyReadback(i);
    screen.showMotorDiagnostic(phase, "PWM DIAG V1", status);
  }
  delay(2);
}
