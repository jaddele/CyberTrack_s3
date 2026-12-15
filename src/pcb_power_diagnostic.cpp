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
bool driving = false;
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
  strlcpy(screen.title, "PCB MOTOR GEAR TEST", sizeof(screen.title));
  strlcpy(screen.network, "USB a-c:LEFT d-f:RIGHT", sizeof(screen.network));
  strlcpy(screen.hint, "A-F:5s g/h:REV 0:STOP", sizeof(screen.hint));
  strlcpy(screen.qr, "上电停车，等待电脑触发", sizeof(screen.qr));
  Serial.println("MOTOR TEST: a-c=LEFT d-f=RIGHT (85/170/255), 650ms jog");
  Serial.println("A-F=5s same gears, g/h=left/right reverse jog, 0=STOP");
}

void loop() {
  const uint32_t now = millis();
  motor.tick(now);
  if (driving && !motor.status().left && !motor.status().right) {
    diagnostic.stop();
    driving = false;
    Serial.println("TEST ABORTED / MOTOR OUTPUT LOST");
  }
  for (unsigned i = 0; i < 8 && Serial.available(); ++i) {
    const char command = Serial.read();
    if (command == '0') {
      diagnostic.stop();
      motor.stop();
      driving = false;
      Serial.println("STOP");
    }
    else if (displayReady && motor.status().healthy && diagnostic.start(command, now)) {
      motor.stop();
      const auto target = diagnostic.target();
      Serial.printf("TEST %c L%d R%d COUNTDOWN 3s; RUN %lums\n", command, target.left,
                    target.right, static_cast<unsigned long>(diagnostic.runMs()));
    }
  }
  const bool wasActive = diagnostic.active();
  const auto wheels = diagnostic.update(now, displayReady && motor.status().healthy);
  if (wheels.left || wheels.right) {
    if (motor.status().left != wheels.left || motor.status().right != wheels.right ||
        now - lastRefresh >= 100) {
      lastRefresh = now;
      driving = motor.setWheels(wheels.left, wheels.right, now);
      if (!driving) diagnostic.stop();
    }
  } else {
    if (driving) motor.stop();
    driving = false;
  }
  if (wasActive && !diagnostic.active()) Serial.println("TEST FINISHED / STOPPED");
  if (now - lastDisplay >= 200) {
    lastDisplay = now;
    if (diagnostic.active()) {
      const uint32_t t = diagnostic.elapsed(now);
      const bool waiting = t < PowerDiagnostic::kCountdownMs;
      const uint32_t end = PowerDiagnostic::kCountdownMs + (waiting ? 0 : diagnostic.runMs());
      snprintf(screen.phase, sizeof(screen.phase), "TEST %c %s %lums", diagnostic.mode(),
               waiting ? "WAIT" : "RUN", static_cast<unsigned long>(end - t));
    } else strlcpy(screen.phase, motor.status().healthy ? "STOPPED - USB READY" : "MCP FAULT - STOPPED", sizeof(screen.phase));
    snprintf(screen.hardware, sizeof(screen.hardware), "L%+d R%+d MCP %s", motor.status().left,
             motor.status().right, pcbMotionErrorName(motor.status().error));
    if (displayReady) display.show(screen);
  }
  delay(2);
}
