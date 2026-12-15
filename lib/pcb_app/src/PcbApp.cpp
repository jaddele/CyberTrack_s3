#include "PcbApp.h"
#include <Arduino.h>
#include <Wire.h>
#include "PcbMotion.h"
#include "PcbDisplay.h"
#include "AudioInput.h"
#include "AudioOutput.h"
#if CYBERTRACK_PCB_STAGE == 4 || CYBERTRACK_PCB_STAGE == 6
#define PCB_HAS_VOICE 1
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "VoiceLink.h"
#include "PcbVoiceDrive.h"
#endif
#if CYBERTRACK_PCB_STAGE >= 3
#include "PcbBle.h"
#endif
#if CYBERTRACK_PCB_STAGE >= 5
#include <WiFi.h>
#include "PcbCamera.h"
#include "../../../include/PcbNetworkConfig.h"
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
#if CYBERTRACK_PCB_STAGE >= 5
bool cameraStarted = false;
void serviceCamera() {
  pcb_camera::poll();
  pcb_camera::Result result;
  if (pcb_camera::takeResult(result) && result.status == pcb_camera::Status::ok)
    snprintf(screen.qr, sizeof(screen.qr), "QR: %s", result.id.c_str());
  if (pcb_camera::status() != pcb_camera::Status::ok || !pcb_camera::serviceHealthy())
    snprintf(screen.qr, sizeof(screen.qr), "QR: %s", pcb_camera::statusName(pcb_camera::status()));
}
#endif
#ifdef PCB_HAS_VOICE
VoiceLink voice;
#ifdef CYBERTRACK_STAGGER
PcbVoiceDrive drive(true);
#else
PcbVoiceDrive drive;
#endif
bool stopHeld = false;
uint32_t stopAt = 0;
bool voiceStarted = false, greetingRequested = false;
uint32_t audioAt = 0, lastMicAt = 0;
#ifdef CYBERTRACK_DIALOGUE
uint32_t replyId = 0, lastPlaybackAt = 0;
bool suppressEcho = false;

void serviceReply(bool canPlay, uint32_t now) {
  const auto state = speaker.state();
  if (replyId && (state == GreetingState::Done || state == GreetingState::Failed)) {
    if (state == GreetingState::Done) voice.played = replyId;
    voice.replies.release();
    replyId = 0;
  }
  uint32_t samples, id;
  if (const auto *pcm = voice.replies.take(samples, id)) {
    if (canPlay && !suppressEcho && !motor.status().left && !motor.status().right &&
        speaker.requestReply(pcm, samples)) replyId = id;
    else voice.replies.release();
  }
  if (replyId || state == GreetingState::Queued || state == GreetingState::Playing) {
    lastPlaybackAt = now;
    suppressEcho = true;
  } else if (now - lastPlaybackAt >= 500) {
    suppressEcho = false;
  }
}
#endif
#endif
#if CYBERTRACK_PCB_STAGE >= 3
PcbBle ble;
bool bleReady = false;
void serviceBle(bool ready, bool voiceOwns = false) {
  if (!bleReady) return; // Motor starts disabled; a failed BLE init never enables it.
  if (ble.consumeDisconnect() || (!voiceOwns && (!ble.connected() || !ready))) {
    if (motor.status().left || motor.status().right) motor.stop();
  }
  ble.poll(); // Advertising restart happens after the disconnect stop.
  PcbBleCommand command;
  for (unsigned n = 0; n < 10 && ble.takeCommand(command); ++n) {
    // The BLE callback can run after loop entry. Age against a clock read AFTER
    // dequeue, otherwise a 1ms-newer packet wraps unsigned subtraction.
    const uint32_t acceptedAt = millis();
#ifdef PCB_HAS_VOICE
    if (stopHeld) stopAt = acceptedAt;
#endif
    if (command.type != PcbBleCommandType::Drive || !ready || voiceOwns || !ble.connected() ||
        static_cast<uint32_t>(acceptedAt - command.receivedAtMs) >= 750) motor.stop();
    else motor.setWheels(command.left, command.right, command.receivedAtMs);
  }
}
#endif
#ifdef PCB_HAS_VOICE
void serviceControls(bool ready) {
  VoiceRequest request{};
  voice.takeDrive(request);
  const uint32_t now = millis();
#ifdef CYBERTRACK_CHAT_ONLY
  // Drain and ignore every request. No motor or BLE control runs in this build.
  serviceReply(ready, now);
  const char *phase = !ready ? "WAIT FOR SERVICES - MOTORS OFF" :
      replyId ? "SPEAKING / MOTORS OFF" :
      suppressEcho || speaker.state() != GreetingState::Done ? "AUDIO / MOTORS OFF" :
      !voice.replies.available() ? "NO PSRAM / MOTORS OFF" : "CHAT READY / MOTORS OFF";
  strlcpy(screen.phase, phase, sizeof(screen.phase));
#else
  const bool phone = bleReady && ble.connected();
  if (request.action == 'S') {
    stopHeld = true;
    stopAt = now;
  }
  // A held phone button repeats every 250 ms. Require a release after voice stop.
  if (stopHeld && now - stopAt >= 750) stopHeld = false;
#ifdef CYBERTRACK_DIALOGUE
  serviceReply(ready && !phone && !stopHeld && !request.action, now);
  const bool playbackDone = speaker.state() == GreetingState::Done && !suppressEcho;
#else
  const bool playbackDone = speaker.state() == GreetingState::Done;
#endif
  const bool enabled = ready && playbackDone && !stopHeld;
  const bool voiceOwns = enabled && !phone && voice.driveSupported();
  drive.update(motor, now, voiceOwns, PCB_MOTOR_DUTY, request);
#ifdef CYBERTRACK_DIALOGUE
  if (drive.completedId()) voice.driveDone = drive.completedId();
#endif
  serviceBle(enabled && phone, voiceOwns);
  const uint32_t remaining = drive.remaining(now);
  const char *phase = drive.status();
  if (!motor.status().healthy) phase = "MCP FAULT - PWM OFF";
  else if (!ready) phase = "WAIT FOR SERVICES - STOPPED";
#ifdef CYBERTRACK_DIALOGUE
  else if (replyId) phase = "SPEAKING / MOTORS OFF";
  else if (suppressEcho) phase = "AUDIO / MOTORS OFF";
#endif
  else if (!playbackDone) phase = "WAIT FOR GREETING - STOPPED";
  else if (stopHeld) phase = "STOPPED";
  else if (phone) phase = "BLE CONTROL / VOICE STOP";
  else if (!voice.driveSupported()) phase = "UPDATE PC / SUBTITLES ONLY";
  if (remaining)
    snprintf(screen.phase, sizeof(screen.phase), "%s %lums", phase, static_cast<unsigned long>(remaining));
  else strlcpy(screen.phase, phase, sizeof(screen.phase));
#endif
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
const char *speakerStatus() {
  if (!speakerAttempted) return "NOT STARTED";
  if (!speakerReady) return "INIT FAILED";
  switch (speaker.state()) {
    case GreetingState::Idle: return "READY";
    case GreetingState::Queued: return "QUEUED";
    case GreetingState::Playing: return "PLAYING";
    case GreetingState::Done: return "I2S TX DONE";
    case GreetingState::Failed: return "I2S TX FAILED";
  }
  return "UNKNOWN";
}
void startSpeaker() {
  motor.stop();
  if (!speakerAttempted) {
    speakerAttempted = true; speakerReady = speaker.begin(PCB_GREETING_VOLUME);
  }
  const bool queued = speakerReady && speaker.requestGreeting(true);
  snprintf(screen.phase, sizeof(screen.phase), "SPK: %s", speakerStatus());
  Serial.printf("M01 SPK: request=%s; state=%s; level=%d%%\n",
                queued ? "QUEUED" : "REJECTED", speakerStatus(), PCB_GREETING_VOLUME);
}
void inspectBus() {
  motor.stop();
  Wire.beginTransmission(pcb_board::kRangeAddress);
  const bool range = Wire.endTransmission() == 0;
  Wire.beginTransmission(pcb_board::kMcpAddress);
  const bool mcp = Wire.endTransmission() == 0;
  snprintf(screen.phase, sizeof(screen.phase), "I2C: MCP %s RANGE %s", mcp ? "ACK" : "NO", range ? "ACK" : "NO");
  Serial.printf("M01 I2C: MCP 0x20 %s; RANGE 0x29 %s\n", mcp ? "ACK" : "NO", range ? "ACK" : "NO");
  // VL53L0X identification is read-only. ACK alone is not a distance test.
  if (range) {
    Wire.beginTransmission(0x29); Wire.write(0xc0);
    if (Wire.endTransmission(false) == 0 && Wire.requestFrom(0x29, 1) == 1)
      Serial.printf("RANGE model register C0=0x%02X (expected VL53L0X EE)\n", Wire.read());
  }
}
#if CYBERTRACK_PCB_STAGE == 1
void reportMotorPins() {
  // MCP23008 GPIO (0x09) reads the pin levels, unlike the output latch.
  Wire.beginTransmission(pcb_board::kMcpAddress);
  Wire.write(0x09);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(pcb_board::kMcpAddress, static_cast<uint8_t>(1)) != 1) {
    Serial.println("M01 MOTOR GPIO: MCP READ FAILED");
    return;
  }
  const unsigned pins = Wire.read();
  Serial.printf("M01 MOTOR GPIO: MCP=0x%02X; STBY=%u; AIN1=%u AIN2=%u; BIN1=%u BIN2=%u\n",
                pins, (pins >> 4) & 1, pins & 1, (pins >> 1) & 1,
                (pins >> 2) & 1, (pins >> 3) & 1);
}
#endif
void benchCommand(char command) {
  const uint32_t now = millis();
  switch (command) {
    case '0': motor.stop(); strlcpy(screen.phase, "STOPPED", sizeof(screen.phase)); break;
    case 'i': inspectBus(); break;
    case 'm': startMic(); break;
    case 's': startSpeaker(); break;
    case 'c':
      motor.stop(); screen.colorTest = true;
      Serial.println("M01 DISPLAY: STATIC RGBW TEST; PWM OFF. u=return to UI");
      break;
    case 'u': screen.colorTest = false; Serial.println("M01 DISPLAY: UI"); break;
    case '?':
      Serial.printf("M01 STATUS: uptime=%lu ms; L=%d R=%d; MCP=%s; display_task=%s\n",
          static_cast<unsigned long>(millis()), motor.status().left, motor.status().right,
          pcbMotionErrorName(motor.status().error), screenReady ? "created" : "failed");
      Serial.printf("M01 AUDIO: mic_frames=%lu; AC=%u; speaker=%s\n",
          static_cast<unsigned long>(mic.framesCaptured()), screen.ac, speakerStatus());
#if CYBERTRACK_PCB_STAGE == 1
      reportMotorPins();
#endif
      break;
    case 'r': motor.setWheels(0, PCB_MOTOR_DUTY, now); break;
    case 'R': motor.setWheels(0, -PCB_MOTOR_DUTY, now); break;
    case 'l': motor.setWheels(PCB_MOTOR_DUTY, 0, now); break;
    case 'L': motor.setWheels(-PCB_MOTOR_DUTY, 0, now); break;
#if CYBERTRACK_PCB_STAGE == 1
    // Explicit single-wheel startup checks, all with a 2-second bench limit.
    case 'h': motor.setBenchWheel(0, 255, now); break;
    case 'H': motor.setBenchWheel(0, -255, now); break;
    case 'j': motor.setBenchWheel(255, 0, now); break;
    case 'J': motor.setBenchWheel(-255, 0, now); break;
#endif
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
  snprintf(screen.network, sizeof(screen.network), "PWM %d/255 / LIFT WHEELS", PCB_MOTOR_DUTY);
  strlcpy(screen.hint, "AUTO: 5s WAIT -> 2s FORWARD -> STOP", sizeof(screen.hint));
  demoAt = millis();
  demo.begin(demoAt, motorReady && screenReady, PCB_MOTOR_DUTY);
#endif
#if CYBERTRACK_PCB_STAGE == 1
  strlcpy(screen.phase, motorReady ? "STOPPED - USB TESTS READY" : "MCP FAULT - PWM OFF", sizeof(screen.phase));
  Serial.println("PCB M01: i=I2C, m=mic, s=speaker, r/R=right+/-, l/L=left+/-, 0=stop");
  Serial.println("r/R/l/L expire at 750ms. Directions/duty UNCALIBRATED.");
  Serial.println("M01 display diagnostics: c=static RGBW, u=UI, ?=status (no motion)");
  Serial.println("M01 bench: h/H=right +/-, j/J=left +/-, 255 for 2000ms (lift wheels first)");
#endif
#if CYBERTRACK_PCB_STAGE >= 3 && !defined(CYBERTRACK_CHAT_ONLY)
  strlcpy(screen.title, "PCB M03 BLE", sizeof(screen.title));
  strlcpy(screen.hint, "BLE: F1..3 B/L/R1..3 S", sizeof(screen.hint));
  bleReady = ble.begin();
  if (!bleReady) strlcpy(screen.phase, "BLE INIT FAILED", sizeof(screen.phase));
#endif
#ifdef PCB_HAS_VOICE
  strlcpy(screen.title, "PCB M04 VOICE DRIVE", sizeof(screen.title));
  strlcpy(screen.qr, "说：小车前进两秒 / 停车", sizeof(screen.qr));
  startMic();
  // Initialize, but schedule the greeting later; recording runs through playback.
  speakerAttempted = true;
  speakerReady = speaker.begin(PCB_GREETING_VOLUME);
  voiceStarted = voice.begin();
  audioAt = lastMicAt = millis();
#endif
#if CYBERTRACK_PCB_STAGE >= 5
  strlcpy(screen.title, "PCB M05 QR CAMERA + BLE", sizeof(screen.title));
#ifndef PCB_HAS_VOICE
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  if (strlen(CYBERTRACK_WIFI_SSID)) WiFi.begin(CYBERTRACK_WIFI_SSID, CYBERTRACK_WIFI_PASSWORD);
#endif
  cameraStarted = pcb_camera::begin(CYBERTRACK_VISION_HOST, CYBERTRACK_VISION_PORT);
  strlcpy(screen.qr, cameraStarted ? "QR: initializing" : "QR: SET PC IPV4 / INIT FAILED", sizeof(screen.qr));
#endif
#ifdef CYBERTRACK_CHAT_ONLY
  strlcpy(screen.title, "PCB M09 CHAT ONLY + QR", sizeof(screen.title));
#elif defined(CYBERTRACK_STAGGER)
  strlcpy(screen.title, "PCB M09 STAGGER 80ms", sizeof(screen.title));
#elif defined(CYBERTRACK_DIALOGUE)
  strlcpy(screen.title, "PCB M09 CHAT + DRIVE + QR", sizeof(screen.title));
#elif CYBERTRACK_PCB_STAGE == 6
  strlcpy(screen.title, "PCB M06 VOICE DRIVE + QR", sizeof(screen.title));
#endif
}
void pcbLoop() {
  const uint32_t now = millis();
  motor.tick(now);
#if CYBERTRACK_PCB_STAGE >= 5
  serviceCamera();
#endif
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
  if (elapsed < StageSequence::kCountdownMs && !demo.done() && !demo.fault())
    snprintf(screen.phase, sizeof(screen.phase), "START IN %lus",
             (static_cast<unsigned long>(StageSequence::kCountdownMs) - elapsed + 999) / 1000);
  else strlcpy(screen.phase, demo.status(), sizeof(screen.phase));
#endif
#if CYBERTRACK_PCB_STAGE >= 3
  bool ready = screenReady && motor.status().healthy;
#ifdef PCB_HAS_VOICE
  ready = ready && micReady && speakerReady && voiceStarted && voice.serviceHealthy() &&
          static_cast<uint32_t>(now - lastMicAt) < 1000 && speaker.state() != GreetingState::Failed;
#endif
#if CYBERTRACK_PCB_STAGE >= 5
  ready = ready && cameraStarted && pcb_camera::serviceHealthy();
#endif
#ifdef PCB_HAS_VOICE
  serviceControls(ready);
#else
  serviceBle(ready);
  strlcpy(screen.phase, bleReady ? (ble.connected() ? "BLE CONTROL / 750ms STOP" : "BLE WAIT - STOPPED") : "BLE FAILED - STOPPED", sizeof(screen.phase));
  strlcpy(screen.network, "CyberTrack-S3 F1..3 B/L/R S", sizeof(screen.network));
#endif
#if CYBERTRACK_PCB_STAGE >= 5
  strlcpy(screen.network, WiFi.status() == WL_CONNECTED ? "WIFI OK / QR PC PORT 8766" : "WAITING FOR WIFI", sizeof(screen.network));
  if (!pcb_camera::serviceHealthy()) strlcpy(screen.phase, "QR NOT READY - MOTORS OFF", sizeof(screen.phase));
#endif
#endif
  AudioFrame frame;
  for (unsigned n = 0; micReady && n < 6 && mic.receive(frame); ++n) {
    screen.ac = frame.acRms; screen.dc = frame.dcOffset;
#ifdef PCB_HAS_VOICE
    lastMicAt = now;
#ifdef CYBERTRACK_DIALOGUE
    // Keep the VAD timeline continuous without recognizing our own speaker.
    if (suppressEcho) memset(frame.samples, 0, sizeof(frame.samples));
#endif
    voice.sendPcm(reinterpret_cast<const uint8_t *>(frame.samples), sizeof(frame.samples), frame.capturedAt);
#endif
  }
  screen.audio = micReady;
  screen.mic = mic.framesCaptured();
#ifdef PCB_HAS_VOICE
  String transcript;
  if (voice.takeTranscript(transcript)) strlcpy(screen.transcript, transcript.c_str(), sizeof(screen.transcript));
  screen.tx = voice.sentFrames(); screen.text = voice.transcriptCount();
  strlcpy(screen.network, voice.status(), sizeof(screen.network));
  if (!greetingRequested && micReady && speakerReady && static_cast<uint32_t>(now - audioAt) >= 10000) {
    greetingRequested = true; speaker.requestGreeting();
  }
  if (!micReady || !speakerReady || static_cast<uint32_t>(now - lastMicAt) >= 1000 || speaker.state() == GreetingState::Failed)
    strlcpy(screen.phase, "AUDIO FAULT - MOTORS OFF", sizeof(screen.phase));
  else if (!voice.serviceHealthy()) strlcpy(screen.phase, "VOICE NOT READY - MOTORS OFF", sizeof(screen.phase));
#endif
  const auto &s = motor.status();
  snprintf(screen.hardware, sizeof(screen.hardware), "L%+d R%+d MCP %s", s.left, s.right, pcbMotionErrorName(s.error));
  if (static_cast<uint32_t>(now - lastPaint) >= 250) {
    lastPaint = now;
#if CYBERTRACK_PCB_STAGE == 1
    if (strncmp(screen.phase, "SPK: ", 5) == 0)
      snprintf(screen.phase, sizeof(screen.phase), "SPK: %s", speakerStatus());
#endif
    if (screenReady) display.show(screen);
  }
  delay(2); // Yield; wheel timing never depends on a blocking multi-second delay.
}
}  // namespace cybertrack
