#include <Arduino.h>

#include "BleRemote.h"
#include "MotionController.h"

namespace {

cybertrack::MotionController motionController;
cybertrack::BleRemote bleRemote(motionController);
bool bleStarted = false;
cybertrack::WheelOutput lastLoggedOutput = {0, 0};

}  // namespace

void setup() {
  Serial.begin(115200);

  bleStarted = bleRemote.begin();
  if (bleStarted) {
    Serial.println("BLE ready: CyberTrack-S3");
    Serial.println("Commands: F1-F3, B1-B3, L1-L3, R1-R3, S");
  } else {
    Serial.println("BLE startup failed; motion remains stopped.");
  }
}

void loop() {
  const uint32_t nowMs = millis();
  if (bleStarted) {
    bleRemote.poll(nowMs);
  }

  const cybertrack::WheelOutput output = motionController.update(nowMs);
  if (output.leftPwm != lastLoggedOutput.leftPwm ||
      output.rightPwm != lastLoggedOutput.rightPwm) {
    Serial.printf("Motion request: left=%d right=%d\n", output.leftPwm,
                  output.rightPwm);
    lastLoggedOutput = output;
  }

  // Keep the loop responsive so disconnect and command timeout are serviced quickly.
  delay(10);
}
