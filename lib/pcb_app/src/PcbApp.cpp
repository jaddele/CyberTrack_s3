#include "PcbApp.h"
#include <Arduino.h>
#include <Wire.h>
#include "PcbMotion.h"
#include "PcbDisplay.h"
#include "AudioInput.h"
#include "AudioOutput.h"
#if CYBERTRACK_PCB_STAGE >= 3
#include "PcbBle.h"
#endif
#include "../../../include/PcbBoard.h"
#if __has_include("../../../include/pcb_config.h")
#include "../../../include/pcb_config.h"
#else
#include "../../../include/pcb_config.example.h"
#endif

static_assert(PCB_MOTOR_DUTY >= 0 && PCB_MOTOR_DUTY <= 255, "Invalid PCB motor duty");
static_assert(PCB_GREETING_VOLUME >= 0 && PCB_GREETING_VOLUME <= 100, "Invalid speaker volume");
namespace cybertrack {
namespace {
PcbMotion motor;
PcbDisplay display;
PcbScreen screen;
AudioInput mic;
AudioOutput speaker;
bool micReady = false, speakerReady = false, screenReady = false;
bool micAttempted = false, speakerAttempted = false;
uint32_t lastPaint = 0;
#if CYBERTRACK_PCB_STAGE >= 3
PcbBle ble;
bool bleReady = false;
void serviceBle(uint32_t now, bool ready) {
  if (!bleReady) { motor.stop(); return; }
  ble.poll();
  if (ble.consumeDisconnect() || !ble.connected() || !ready) motor.stop();
  PcbBleCommand command;
  for (unsigned n = 0; n < 10 && ble.takeCommand(command); ++n) {
    if (command.type != PcbBleCommandType::Drive || !ready || !ble.connected() ||
        static_cast<uint32_t>(now - command.receivedAtMs) >= 750) motor.stop();
    else motor.setWheels(command.left, command.right, command.receivedAtMs);
  }
}
#endif
#if CYBERTRACK_PCB_STAGE == 2
StageSequence demo;
uint32_t demoAt = 0, lastDemoDrive = 0;
#endif

void startMic() {
  if (!micAttempted) { micAttempted = true; micReady = mic.begin(); }
  strlcpy(screen.phase, micReady ? "MIC OK - SPEAK NOW" : "MIC INIT FAILED", sizeof(screen.phase));
}
void startSpeaker() {
  if (!speakerAttempted) {
    speakerAttempted = true; speakerReady = speaker.begin(PCB_GREETING_VOLUME);
  }
  if (speakerReady) speaker.requestGreeting();
  strlcpy(screen.phase, speakerReady ? "GREETING (ONCE)" : "AMP INIT FAILED", sizeof(screen.phase));
}
void inspectBus() {
  motor.stop();
  Wire.beginTransmission(pcb_board::kRangeAddress);
  const bool range = Wire.endTransmission() == 0;
  Wire.beginTransmission(pcb_board::kMcpAddress);
  const bool mcp = Wire.endTransmission() == 0;
  snprintf(screen.phase, sizeof(screen.phase), "I2C: MCP %s RANGE %s", mcp ? "ACK" : "NO", range ? "ACK" : "NO");
  // VL53L0X identification is read-only. ACK alone is not a distance test.
  if (range) {
    Wire.beginTransmission(0x29); Wire.write(0xc0);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(0x29, 1) == 1)
      Serial.printf("RANGE model register C0=0x%02X (expected VL53L0X EE)\n", Wire.read());
  }
}
void benchCommand(char command) {
  const uint32_t now = millis();
  switch (command) {
    case '0': motor.stop(); strlcpy(screen.phase, "STOPPED", sizeof(screen.phase)); break;
    case 'i': inspectBus(); break;
    case 'm': startMic(); break;
    case 's': startSpeaker(); break;
    case 'r': motor.setWheels(0, PCB_MOTOR_DUTY, now); break;
    case 'R': motor.setWheels(0, -PCB_MOTOR_DUTY, now); break;
    case 'l': motor.setWheels(PCB_MOTOR_DUTY, 0, now); break;
    case 'L': motor.setWheels(-PCB_MOTOR_DUTY, 0, now); break;
    default: break;
  }
}
}

void pcbSetup() {
  // Local GPIO PWM goes low before any screen/network initialization.
  pinMode(pcb_board::kPwmLeft, OUTPUT); digitalWrite(pcb_board::kPwmLeft, LOW);
  pinMode(pcb_board::kPwmRight, OUTPUT); digitalWrite(pcb_board::kPwmRight, LOW);
  Serial.begin(115200);
  Wire.begin(pcb_board::kSda, pcb_board::kScl, 100000);
  Wire.setTimeOut(20);
  const bool motorReady = motor.begin({PCB_INVERT_LEFT, PCB_INVERT_RIGHT});
  screenReady = display.begin();
#if CYBERTRACK_PCB_STAGE == 2
  strlcpy(screen.title, "PCB M02 AUTO DEMO", sizeof(screen.title));
  strlcpy(screen.network, "ONE SHOT / LIFT WHEELS", sizeof(screen.network));
  demoAt = millis();
  demo.begin(demoAt, motorReady && screenReady, PCB_MOTOR_DUTY);
#endif
  strlcpy(screen.phase, motorReady ? "STOPPED - USB TESTS READY" : "MCP FAULT - PWM OFF", sizeof(screen.phase));
  Serial.println("PCB M01: i=I2C, m=mic, s=speaker, r/R=right+/-, l/L=left+/-, 0=stop");
  Serial.println("Each wheel command expires at 750ms. Directions/duty UNCALIBRATED.");
#if CYBERTRACK_PCB_STAGE >= 3
  strlcpy(screen.title, "PCB M03 BLE", sizeof(screen.title));
  bleReady = ble.begin();
  if (!bleReady) strlcpy(screen.phase, "BLE INIT FAILED", sizeof(screen.phase));
#endif
}
void pcbLoop() {
  const uint32_t now = millis();
  motor.tick(now);
#if CYBERTRACK_PCB_STAGE == 1
  for (unsigned n = 0; n < 8 && Serial.available(); ++n) benchCommand(Serial.read());
#elif CYBERTRACK_PCB_STAGE == 2
  const auto requested = demo.update(now, screenReady && motor.status().healthy);
  if (requested.left || requested.right) {
    if (motor.status().left != requested.left || motor.status().right != requested.right ||
        static_cast<uint32_t>(now - lastDemoDrive) >= 100) {
      lastDemoDrive = now;
      motor.setWheels(requested.left, requested.right, now);
    }
  } else if (motor.status().left || motor.status().right) motor.stop();
  const uint32_t elapsed = now - demoAt;
  if (elapsed < 5000 && !demo.done() && !demo.fault())
    snprintf(screen.phase, sizeof(screen.phase), "START IN %lus", (5000UL - elapsed + 999) / 1000);
  else strlcpy(screen.phase, demo.status(), sizeof(screen.phase));
#endif
#if CYBERTRACK_PCB_STAGE >= 3
  serviceBle(now, screenReady && motor.status().healthy);
  strlcpy(screen.phase, bleReady ? (ble.connected() ? "BLE CONTROL / 750ms STOP" : "BLE WAIT - STOPPED") : "BLE FAILED - STOPPED", sizeof(screen.phase));
  strlcpy(screen.network, "CyberTrack-S3 F1..3 B/L/R S", sizeof(screen.network));
#endif
  AudioFrame frame;
  for (unsigned n = 0; micReady && n < 6 && mic.receive(frame); ++n) {
    screen.ac = frame.acRms; screen.dc = frame.dcOffset;
  }
  screen.audio = micReady;
  screen.mic = mic.framesCaptured();
  const auto &s = motor.status();
  snprintf(screen.hardware, sizeof(screen.hardware), "L%+d R%+d MCP %s", s.left, s.right, pcbMotionErrorName(s.error));
  if (static_cast<uint32_t>(now - lastPaint) >= 250) {
    lastPaint = now;
    if (screenReady) display.show(screen);
  }
  delay(2); // Yield; wheel timing never depends on a blocking multi-second delay.
}
}  // namespace cybertrack
