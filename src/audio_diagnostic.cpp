#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <stdio.h>
#include "AudioInput.h"
#include "AudioOutput.h"
#include "AudioDiagnosticSchedule.h"
#include "Display.h"
#include "VoiceLink.h"
#ifdef CYBERTRACK_AUDIO_MOTOR
#include "AudioMotorSequence.h"
#include "MotionOutput.h"
#include "MotorDriver.h"
#endif

namespace {
constexpr uint8_t kMotorPins[] = {4, 3, 2, 1};
cybertrack::Display display;
cybertrack::AudioInput microphone;
cybertrack::AudioOutput speaker;
cybertrack::VoiceLink voiceLink;
cybertrack::AudioDiagnosticSchedule schedule;
#ifdef CYBERTRACK_AUDIO_MOTOR
cybertrack::MotorDriver motor;
cybertrack::AudioMotorSequence motorSequence;
bool motorReady = false;
#endif
bool micReady = false, speakerReady = false, networkReady = false;
bool greetingRequestFailed = false;
uint16_t rms = 0;
int16_t dc = 0;
uint32_t lastDisplay = 0;
String transcript;

const char *speakerStatus() {
  if (!speakerReady || greetingRequestFailed) return "FAIL";
  switch (speaker.state()) {
    case cybertrack::GreetingState::Idle: return "WAIT";
    case cybertrack::GreetingState::Queued: return "QUEUE";
    case cybertrack::GreetingState::Playing: return "PLAY";
    case cybertrack::GreetingState::Done: return "DONE";
    case cybertrack::GreetingState::Failed: return "FAIL";
  }
  return "FAIL";
}
}

void setup() {
  for (uint8_t pin : kMotorPins) { digitalWrite(pin, LOW); pinMode(pin, OUTPUT); }
#ifdef CYBERTRACK_AUDIO_MOTOR
  motorReady = motor.begin();
#endif
  if (!display.begin()) return;
#ifdef CYBERTRACK_AUDIO_MOTOR
  if (!motorReady) { motor.stop(); display.showStartupError("Motor init failed"); return; }
#endif
  micReady = microphone.begin();
  speakerReady = speaker.begin();
  schedule.begin(millis());
  networkReady = voiceLink.begin();
}

void loop() {
#ifdef CYBERTRACK_AUDIO_MOTOR
  if (!motorReady) { delay(10); return; }
  const uint32_t motorNow = millis();
  const bool testReady = micReady && speakerReady && networkReady &&
                         voiceLink.serviceHealthy() &&
                         speaker.state() == cybertrack::GreetingState::Done;
  const auto wheels = motorSequence.update(motorNow, testReady);
  motor.apply(cybertrack::WheelPwm::setWheels(wheels.left, wheels.right, 255).motors);
#else
  for (uint8_t pin : kMotorPins) digitalWrite(pin, LOW);
#endif
  cybertrack::AudioFrame frame = {};
  for (unsigned i = 0; i < 6 && micReady && microphone.receive(frame); ++i) {
    rms = frame.acRms;
    dc = frame.dcOffset;
    if (networkReady) voiceLink.sendPcm(reinterpret_cast<const uint8_t *>(frame.samples), sizeof(frame.samples));
  }
  if (networkReady) {
    String incoming;
    if (voiceLink.takeTranscript(incoming)) transcript = incoming;
  }
  const uint32_t now = millis();
  if (schedule.takeGreeting(now, micReady, speakerReady)) {
    if (!speaker.requestGreeting()) greetingRequestFailed = true;
  }
  if (now - lastDisplay >= 250) {
    lastDisplay = now;
    cybertrack::AudioDisplayStatus audio = {};
    audio.acRms = rms;
    audio.dcOffset = dc;
    audio.frames = microphone.framesCaptured();
    audio.sentFrames = networkReady ? voiceLink.sentFrames() : 0;
    audio.recognized = networkReady ? voiceLink.transcriptCount() : 0;
    char status[64];
#ifdef CYBERTRACK_AUDIO_MOTOR
    snprintf(status, sizeof(status), "AM1 MIC %s SPK %s", micReady ? "OK" : "FAIL", speakerStatus());
    const char *phase = motorSequence.status();
#else
    snprintf(status, sizeof(status), "MIC %s SPK %s MOTORS OFF", micReady ? "OK" : "FAIL", speakerStatus());
    const char *phase = "AUDIO DIAG V1";
#endif
    display.show(phase, 0,
                 networkReady ? voiceLink.status() : "VOICE CONFIG / INIT ERROR",
                 audio, {}, transcript.c_str(), now, status);
  }
  delay(2);
}
