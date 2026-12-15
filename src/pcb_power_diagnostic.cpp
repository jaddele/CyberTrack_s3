#include <Arduino.h>
#include <Wire.h>
#include "PcbMotion.h"
#include "PcbDisplay.h"
#include "PowerDiagnostic.h"
#include "../include/PcbBoard.h"
#if __has_include("../include/pcb_config.h")
#include "../include/pcb_config.h"
#else
#include "../include/pcb_config.example.h"
#endif

using namespace cybertrack;
namespace {
PcbMotion motor;
PcbDisplay display;
PcbScreen screen;
PowerDiagnostic diagnostic;
bool displayReady = false;
uint32_t lastRefresh = 0, lastDisplay = 0;
}

void setup() {
  pinMode(pcb_board::kPwmLeft, OUTPUT);
  digitalWrite(pcb_board::kPwmLeft, LOW);
  pinMode(pcb_board::kPwmRight, OUTPUT);
  digitalWrite(pcb_board::kPwmRight, LOW);
  Serial.begin(115200);
  Wire.begin(pcb_board::kSda, pcb_board::kScl, 100000);
  Wire.setTimeOut(20);
  motor.begin({PCB_INVERT_LEFT, PCB_INVERT_RIGHT});
  displayReady = display.begin();
  strlcpy(screen.title, "PCB POWER DIAGNOSTIC", sizeof(screen.title));
  strlcpy(screen.network, "USB 1:L 2:R 3:BOTH 4:STAG", sizeof(screen.network));
  strlcpy(screen.hint, "0 STOP / 3s WAIT / 2s RUN", sizeof(screen.hint));
  strlcpy(screen.qr, "上电停车，等待电脑触发", sizeof(screen.qr));
  Serial.println("POWER TEST: 1=LEFT 2=RIGHT 3=BOTH 4=STAGGER 0=STOP; 3s wait, 2s run");
}

void loop() {
  uint32_t now = millis();
  motor.tick(now);
  for (unsigned i = 0; i < 8 && Serial.available(); ++i) {
    const char command = Serial.read();
    if (command == '0') { diagnostic.stop(); motor.stop(); Serial.println("STOP"); }
    else if (displayReady && motor.status().healthy && diagnostic.start(command, now)) {
      motor.stop();
      Serial.printf("TEST %c COUNTDOWN 3s\n", command);
    }
  }
  const bool wasActive = diagnostic.active();
  const auto wheels = diagnostic.update(now, displayReady && motor.status().healthy);
  if (wheels.left || wheels.right) {
    if (motor.status().left != wheels.left || motor.status().right != wheels.right ||
        now - lastRefresh >= 100) {
      lastRefresh = now;
      if (!motor.setWheels(wheels.left, wheels.right, now)) diagnostic.stop();
    }
  } else if (motor.status().left || motor.status().right) motor.stop();
  if (wasActive && !diagnostic.active()) Serial.println("TEST FINISHED / STOPPED");
  if (now - lastDisplay >= 200) {
    lastDisplay = now;
    if (diagnostic.active()) {
      const uint32_t t = diagnostic.elapsed(now);
      snprintf(screen.phase, sizeof(screen.phase), "TEST %c %s %lums", diagnostic.mode(),
               t < 3000 ? "WAIT" : "RUN", static_cast<unsigned long>(t < 3000 ? 3000-t : 5000-t));
    } else strlcpy(screen.phase, motor.status().healthy ? "STOPPED - USB READY" : "MCP FAULT - STOPPED", sizeof(screen.phase));
    snprintf(screen.hardware, sizeof(screen.hardware), "L%+d R%+d MCP %s", motor.status().left,
             motor.status().right, pcbMotionErrorName(motor.status().error));
    if (displayReady) display.show(screen);
  }
  delay(2);
}
