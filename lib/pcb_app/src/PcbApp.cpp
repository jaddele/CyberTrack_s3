#include "PcbApp.h"
#include <Arduino.h>
#include <Wire.h>
#include "PcbMotion.h"
#include "PcbDisplay.h"
#include "AudioInput.h"
#include "AudioOutput.h"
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
  strlcpy(screen.phase, motorReady ? "STOPPED - USB TESTS READY" : "MCP FAULT - PWM OFF", sizeof(screen.phase));
  Serial.println("PCB M01: i=I2C, m=mic, s=speaker, r/R=right+/-, l/L=left+/-, 0=stop");
  Serial.println("Each wheel command expires at 750ms. Directions/duty UNCALIBRATED.");
}
void pcbLoop() {
  const uint32_t now = millis();
  motor.tick(now);
  for (unsigned n = 0; n < 8 && Serial.available(); ++n) benchCommand(Serial.read());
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
