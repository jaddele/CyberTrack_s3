#include <Arduino.h>
#include <HTTPClient.h>  // ArduinoWebsockets includes the ESP32 transport headers.
#include <WiFi.h>  // Makes the ESP32 framework's Wi-Fi library visible to PlatformIO.
#include <WiFiClientSecure.h>  // Required by ArduinoWebsockets even for plain ws:// links.

#include "AudioInput.h"
#include "AudioOutput.h"
#include "BringupSequence.h"
#include "Display.h"
#include "MotionOutput.h"
#include "MotorDriver.h"
#include "VoiceLink.h"

namespace {
cybertrack::MotorDriver motor;
cybertrack::Display display;
cybertrack::AudioInput microphone;
cybertrack::AudioOutput speaker;
cybertrack::VoiceLink voiceLink;
#ifdef CYBERTRACK_FULL_MOTION
cybertrack::BringupSequence sequence(5000);
#else
cybertrack::BringupSequence sequence;
#endif

bool hardwareReady = false;
uint32_t lastDisplayUpdate = 0;
uint16_t microphoneRms = 0;
int16_t microphoneDcOffset = 0;
String latestTranscript;
cybertrack::MotionOutput currentMotion = {};

void showStartupFailure(const char *message) {
  motor.stop();
  display.showStartupError(message);
}

bool reconnectAllowed(cybertrack::TestPhase phase) {
  return phase == cybertrack::TestPhase::Idle ||
         phase == cybertrack::TestPhase::Fault ||
         phase == cybertrack::TestPhase::Listening;
}

void updateDisplay(uint32_t now) {
  if (static_cast<uint32_t>(now - lastDisplayUpdate) < 250) return;
  lastDisplayUpdate = now;

  String connection = voiceLink.status();
  const uint32_t dropped = voiceLink.droppedFrames() + microphone.droppedFrames();
  if (dropped) {
    connection += " / PCM DROPPED ";
    connection += String(dropped);
  }
  cybertrack::AudioDisplayStatus audio = {};
  audio.acRms = microphoneRms;
  audio.dcOffset = microphoneDcOffset;
  audio.frames = microphone.framesCaptured();
  audio.sentFrames = voiceLink.sentFrames();
  audio.recognized = voiceLink.transcriptCount();

  cybertrack::MotorDisplayStatus motors = {};
  motors.left = currentMotion.left;
  motors.right = currentMotion.right;
  motors.pwmFrequencyHz = motor.pwmFrequencyReadback();
  for (uint8_t i = 0; i < 4; ++i) {
    motors.pwmDuty[i] = motor.pwmDutyReadback(i);
  }
  display.show(sequence.status(), sequence.remainingSeconds(now),
               connection.c_str(), audio, motors, latestTranscript.c_str(), now);
#ifdef CYBERTRACK_FULL_MOTION
  voiceLink.setDiagnostics(now, audio.frames, display.renderedFrames(),
                           static_cast<uint8_t>(sequence.phase()));
#endif
}
}  // namespace

void setup() {
  // Configure the motor outputs first so reset and startup always begin stopped.
  if (!motor.begin()) {
    display.begin();
    showStartupFailure("电机输出初始化失败");
    return;
  }

  if (!display.begin()) {
    motor.stop();
    return;
  }

  const bool microphoneReady = microphone.begin();
#ifdef CYBERTRACK_FULL_MOTION
  const bool speakerReady = speaker.begin(80);
#else
  const bool speakerReady = speaker.begin();
#endif
  if (!microphoneReady || !speakerReady) {
    showStartupFailure(microphoneReady ? "功放/I2S 初始化失败"
                                       : "麦克风/I2S 初始化失败");
    return;
  }

  if (!voiceLink.begin()) {
    showStartupFailure("请填写 Wi-Fi 和电脑地址");
    return;
  }
  hardwareReady = true;
  display.show("WAITING FOR VOICE SERVICE", 0, voiceLink.status(),
               cybertrack::AudioDisplayStatus{},
               cybertrack::MotorDisplayStatus{}, "", millis());
}

void loop() {
  if (!hardwareReady) {
    motor.stop();
    vTaskDelay(pdMS_TO_TICKS(20));
    return;
  }

  cybertrack::AudioFrame frame = {};
  for (unsigned i = 0; i < 6 && microphone.receive(frame); ++i) {
    microphoneRms = frame.acRms;
    microphoneDcOffset = frame.dcOffset;
    voiceLink.sendPcm(reinterpret_cast<const uint8_t *>(frame.samples),
                      sizeof(frame.samples));
  }

  String transcript;
  if (voiceLink.takeTranscript(transcript)) latestTranscript = transcript;

  const uint32_t now = millis();
  const bool healthy = voiceLink.serviceHealthy();
  if (sequence.phase() == cybertrack::TestPhase::Idle && healthy) {
    sequence.begin(now);
  }

  const cybertrack::WheelRequest wheels = sequence.update(now, healthy);
#ifdef CYBERTRACK_FULL_MOTION
  currentMotion = cybertrack::WheelPwm::setWheels(wheels.left, wheels.right, 255);
#else
  currentMotion = cybertrack::WheelPwm::setWheels(wheels.left, wheels.right);
#endif
  motor.apply(currentMotion.motors);

  if (sequence.takeGreetingRequest() && !speaker.requestGreeting()) {
    sequence.markGreetingFailed();
    latestTranscript = "[错误] 问候语音未能启动";
  }
  if (sequence.phase() == cybertrack::TestPhase::Greeting) {
    const cybertrack::GreetingState state = speaker.state();
    if (state == cybertrack::GreetingState::Done) {
      sequence.markGreetingComplete();
    } else if (state == cybertrack::GreetingState::Failed) {
      sequence.markGreetingFailed();
      latestTranscript = "[错误] 问候语音播放失败";
    }
  }

  voiceLink.setReconnectAllowed(reconnectAllowed(sequence.phase()));
  updateDisplay(now);
  vTaskDelay(pdMS_TO_TICKS(1));
}
