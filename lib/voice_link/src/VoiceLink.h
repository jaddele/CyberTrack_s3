#pragma once

#include <Arduino.h>
#include <ArduinoWebsockets.h>
#include "VoiceRequest.h"
#ifdef CYBERTRACK_DIALOGUE
#include "ReplyBuffer.h"
#endif

namespace cybertrack {
class VoiceLink {
 public:
  bool begin();
  void setReconnectAllowed(bool allowed);
  bool serviceHealthy() const;
  bool takeTranscript(String &text);
  bool sendPcm(const uint8_t *data, size_t length, uint32_t capturedAt = 0);
  bool driveSupported() const { return timedPcm_; }
  bool takeDrive(VoiceRequest &request);
#ifdef CYBERTRACK_DIALOGUE
  ReplyBuffer replies;
  std::atomic<uint32_t> driveDone{0}, played{0};
#endif
  uint32_t droppedFrames() const;
  uint32_t sentFrames() const { return sentFrames_; }
  uint32_t transcriptCount() const { return transcriptCount_; }
  const char *status() const;
#ifdef CYBERTRACK_FULL_MOTION
  void setDiagnostics(uint32_t loopMs, uint32_t micFrames, uint32_t displayFrames,
                      uint8_t phase);
#endif

 private:
  struct TranscriptMessage {
    char text[384];
  };

  static void taskEntry(void *argument);
  void task();
  void onMessage(websockets::WebsocketsMessage message);
  void onEvent(websockets::WebsocketsEvent event, String data);
  void closeConnection(uint32_t now);
  void discardQueuedPcm();
  void addDroppedFrames(uint32_t count = 1);

  websockets::WebsocketsClient client_;
  QueueHandle_t pcmFrames_ = nullptr;
  QueueHandle_t transcripts_ = nullptr;
  QueueHandle_t requests_ = nullptr;
  volatile bool timedPcm_ = false;
  uint32_t lastRequestId_ = 0;
  TaskHandle_t taskHandle_ = nullptr;
  volatile uint32_t lastPongAt_ = 0;
  uint32_t droppedFrames_ = 0;
  // The main loop and the network task can report a lost frame concurrently.
  mutable portMUX_TYPE droppedFramesMux_ = portMUX_INITIALIZER_UNLOCKED;
#ifdef CYBERTRACK_FULL_MOTION
  struct DiagnosticState { uint32_t loopMs; uint32_t micFrames; uint32_t displayFrames; uint8_t phase; };
  DiagnosticState diagnostics_ = {};
  portMUX_TYPE diagnosticsMux_ = portMUX_INITIALIZER_UNLOCKED;
#endif
  volatile uint32_t sentFrames_ = 0;
  volatile uint32_t transcriptCount_ = 0;
  volatile uint32_t nextConnectAt_ = 0;
  volatile bool connectAttempted_ = false;
  volatile bool helloReceived_ = false;
  volatile bool socketConnected_ = false;
  volatile bool allowReconnect_ = true;
  volatile bool configured_ = false;
  volatile bool serviceFault_ = false;
  volatile bool disconnectedEvent_ = false;
};
}  // namespace cybertrack
