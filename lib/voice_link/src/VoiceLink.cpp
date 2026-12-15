#include "VoiceLink.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <string.h>

#if __has_include("../../../include/local_config.h")
#include "../../../include/local_config.h"
#else
#include "../../../include/local_config.example.h"
#endif

namespace cybertrack {
namespace {
const uint32_t kHeartbeatMs = 1000;
const uint32_t kHeartbeatTimeoutMs = 3000;
const uint32_t kHandshakeTimeoutMs = 10000;
const uint32_t kReconnectMs = 5000;
const size_t kPcmFrameBytes = 640;
struct TimedFrame {
  uint32_t capturedAt;  // ESP32-S3 little-endian
  uint8_t samples[kPcmFrameBytes];
};
static_assert(sizeof(TimedFrame) == 644, "Unexpected PCM header padding");
const UBaseType_t kPcmQueueFrames = 8;  // 160 ms; all buffers are bounded.
}

bool VoiceLink::begin() {
  configured_ = strlen(CYBERTRACK_WIFI_SSID) > 0 &&
                strlen(CYBERTRACK_VOICE_HOST) > 0 &&
                CYBERTRACK_VOICE_PORT > 0;
  if (!configured_) return false;
#ifdef CYBERTRACK_DIALOGUE
  replies.begin(static_cast<int16_t *>(ps_malloc(ReplyBuffer::capacity)));
#endif

  pcmFrames_ = xQueueCreate(kPcmQueueFrames, sizeof(TimedFrame));
#if CYBERTRACK_PCB_STAGE == 4 || CYBERTRACK_PCB_STAGE == 6
  requests_ = xQueueCreate(1, sizeof(VoiceRequest));
  if (!requests_) return false;
#endif
  transcripts_ = xQueueCreate(1, sizeof(TranscriptMessage));
  if (!pcmFrames_ || !transcripts_) return false;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(CYBERTRACK_WIFI_SSID, CYBERTRACK_WIFI_PASSWORD);
  client_.onMessage([this](websockets::WebsocketsMessage message) {
    onMessage(message);
  });
  client_.onEvent([this](websockets::WebsocketsEvent event, String data) {
    onEvent(event, data);
  });
  return xTaskCreatePinnedToCore(taskEntry, "voice_network", 6144, this, 2,
                                 &taskHandle_, 0) == pdPASS;
}

void VoiceLink::setReconnectAllowed(bool allowed) {
  allowReconnect_ = allowed;
}

#ifdef CYBERTRACK_FULL_MOTION
void VoiceLink::setDiagnostics(uint32_t loopMs, uint32_t micFrames,
                               uint32_t displayFrames, uint8_t phase) {
  portENTER_CRITICAL(&diagnosticsMux_);
  diagnostics_ = {loopMs, micFrames, displayFrames, phase};
  portEXIT_CRITICAL(&diagnosticsMux_);
}
#endif

bool VoiceLink::serviceHealthy() const {
  const uint32_t lastPong = lastPongAt_;
  return configured_ && !serviceFault_ && WiFi.status() == WL_CONNECTED && socketConnected_ &&
         helloReceived_ && !disconnectedEvent_ &&
         static_cast<uint32_t>(millis() - lastPong) < kHeartbeatTimeoutMs;
}

uint32_t VoiceLink::droppedFrames() const {
  portENTER_CRITICAL(&droppedFramesMux_);
  const uint32_t count = droppedFrames_;
  portEXIT_CRITICAL(&droppedFramesMux_);
  return count;
}

void VoiceLink::addDroppedFrames(uint32_t count) {
  if (count == 0) return;
  portENTER_CRITICAL(&droppedFramesMux_);
  droppedFrames_ += count;
  portEXIT_CRITICAL(&droppedFramesMux_);
}

bool VoiceLink::takeTranscript(String &text) {
  if (!transcripts_) return false;
  TranscriptMessage message = {};
  if (xQueueReceive(transcripts_, &message, 0) != pdTRUE) return false;
  text = message.text;
  return true;
}

bool VoiceLink::takeDrive(VoiceRequest &request) {
  return requests_ && xQueueReceive(requests_, &request, 0) == pdTRUE;
}

bool VoiceLink::sendPcm(const uint8_t *data, size_t length, uint32_t capturedAt) {
  if (!pcmFrames_ || !data || length != kPcmFrameBytes) return false;
  if (!serviceHealthy()) {
    addDroppedFrames();
    return false;
  }
  TimedFrame frame;
  frame.capturedAt = capturedAt;
  memcpy(frame.samples, data, length);
  if (xQueueSend(pcmFrames_, &frame, 0) != pdTRUE) {
    addDroppedFrames();
    return false;
  }
  return true;
}

const char *VoiceLink::status() const {
  if (!configured_) return "SET WIFI / PC ADDRESS";
  if (serviceFault_) return "VOICE FAULT - RESTART SERVICE";
  if (WiFi.status() != WL_CONNECTED) return "WAITING FOR WIFI";
  if (!socketConnected_) return "WAITING FOR PC SERVICE";
  if (!helloReceived_) return "LOADING VOICE SERVICE";
  if (!serviceHealthy()) return "VOICE HEARTBEAT LOST";
  return "VOICE SERVICE READY";
}

void VoiceLink::taskEntry(void *argument) {
  static_cast<VoiceLink *>(argument)->task();
}

void VoiceLink::task() {
  uint32_t lastPingAt = 0;
  uint32_t connectedAt = 0;
  uint32_t pingId = 0;
  TimedFrame pcm;

  for (;;) {
    if (client_.available()) client_.poll();
    const uint32_t now = millis();
    // Close the faulty established session once. A replacement session must
    // retain its full hello timeout while the motion-inhibit latch stays set.
    if (serviceFault_ && helloReceived_ && client_.available()) closeConnection(now);

    if (socketConnected_ && !helloReceived_ &&
        static_cast<uint32_t>(now - connectedAt) >= kHandshakeTimeoutMs) {
      closeConnection(now);
    }
    if (helloReceived_ &&
        static_cast<uint32_t>(now - lastPongAt_) >= kHeartbeatTimeoutMs) {
      closeConnection(now);
    }

    if (WiFi.status() != WL_CONNECTED) {
      if (client_.available()) closeConnection(now);
    } else if (allowReconnect_ && !client_.available() &&
               (!connectAttempted_ ||
                static_cast<int32_t>(now - nextConnectAt_) >= 0)) {
      connectAttempted_ = true;
      helloReceived_ = false;
      String address = String("ws://") + CYBERTRACK_VOICE_HOST + ":" +
                       String(CYBERTRACK_VOICE_PORT);
      if (client_.connect(address)) {
        socketConnected_ = true;
        disconnectedEvent_ = false;
        connectedAt = millis();
      } else {
        socketConnected_ = false;
        nextConnectAt_ = now + kReconnectMs;
      }
    }

    if (client_.available() && helloReceived_ &&
        static_cast<uint32_t>(now - lastPingAt) >= kHeartbeatMs) {
      JsonDocument message;
      message["type"] = "ping";
      message["id"] = ++pingId;
#ifdef CYBERTRACK_DIALOGUE
      message["reply_pcm"] = replies.available() ? 1 : 0;
#ifdef CYBERTRACK_CHAT_ONLY
      message["chat_only"] = true;
#endif
      message["done"] = driveDone.exchange(0);
      message["played"] = played.exchange(0);
#endif
#ifdef CYBERTRACK_FULL_MOTION
      DiagnosticState state;
      portENTER_CRITICAL(&diagnosticsMux_);
      state = diagnostics_;
      portEXIT_CRITICAL(&diagnosticsMux_);
      message["diag"]["loop_ms"] = state.loopMs;
      message["diag"]["mic"] = state.micFrames;
      message["diag"]["display"] = state.displayFrames;
      message["diag"]["phase"] = state.phase;
#endif
      String encoded;
      serializeJson(message, encoded);
      if (client_.send(encoded)) {
        lastPingAt = now;
      } else {
        closeConnection(now);
      }
    }

    if (serviceHealthy() && xQueueReceive(pcmFrames_, &pcm, 0) == pdTRUE) {
      const char *payload = timedPcm_ ? reinterpret_cast<const char *>(&pcm)
                                      : reinterpret_cast<const char *>(pcm.samples);
      if (!client_.sendBinary(payload, timedPcm_ ? sizeof(pcm) : kPcmFrameBytes)) {
        addDroppedFrames();  // The frame left the queue but was not sent.
        closeConnection(now);
      } else {
        ++sentFrames_;
      }
    } else if (!serviceHealthy()) {
      discardQueuedPcm();  // Do not replay stale speech after reconnect.
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void VoiceLink::closeConnection(uint32_t now) {
#ifdef CYBERTRACK_DIALOGUE
  replies.discard();
#endif
  if (client_.available()) client_.close();
  socketConnected_ = false;
  helloReceived_ = false;
  disconnectedEvent_ = true;
  nextConnectAt_ = now + kReconnectMs;
  discardQueuedPcm();
  (void)now;
}

void VoiceLink::discardQueuedPcm() {
  if (!pcmFrames_) return;
  TimedFrame staleFrame;
  uint32_t discarded = 0;
  while (xQueueReceive(pcmFrames_, &staleFrame, 0) == pdTRUE) {
    ++discarded;
  }
  addDroppedFrames(discarded);
}

void VoiceLink::onMessage(websockets::WebsocketsMessage message) {
  if (message.isBinary()) {
#ifdef CYBERTRACK_DIALOGUE
    if (serviceHealthy() && timedPcm_ && message.isComplete())
      replies.receive(message.c_str(), message.length(), lastRequestId_, millis());
#endif
    return;
  }
  JsonDocument incoming;
  if (deserializeJson(incoming, message.data())) return;
  const char *type = incoming["type"] | "";
  if (strcmp(type, "hello") == 0 && incoming["ready"] == true) {
    if (helloReceived_) return;
    if (requests_) xQueueReset(requests_);
    lastRequestId_ = 0;
#ifdef CYBERTRACK_DIALOGUE
    replies.newSession();
    driveDone = played = 0;
#endif
    timedPcm_ = requests_ && incoming["voice_drive"] == 1;
    serviceFault_ = false; // A new session handshake is the recovery boundary.
    lastPongAt_ = millis();
    disconnectedEvent_ = false;
    helloReceived_ = true;
    return;
  }
  if (strcmp(type, "pong") == 0) {
    lastPongAt_ = millis();
    return;
  }
  if (strcmp(type, "transcript") == 0 || strcmp(type, "error") == 0) {
    if (strcmp(type, "error") == 0 && incoming["fatal"] == true) serviceFault_ = true;
    const char *value = incoming["text"] | "";
    if (strcmp(type, "error") == 0) value = incoming["message"] | "语音服务错误";
    TranscriptMessage transcript = {};
    if (strcmp(type, "error") == 0) {
      strlcpy(transcript.text, "[服务] ", sizeof(transcript.text));
      strlcpy(transcript.text + strlen(transcript.text), value,
              sizeof(transcript.text) - strlen(transcript.text));
    } else {
      ++transcriptCount_;
      strlcpy(transcript.text, value, sizeof(transcript.text));
      // Subtitles can overwrite each other. A pending stop must survive even
      // if two commands arrive together, so any mailbox overflow means stop.
      const uint32_t id = incoming["id"] | 0U;
#ifdef CYBERTRACK_DIALOGUE
      if (!id || id > lastRequestId_) replies.discard();
#endif
      if (timedPcm_ && serviceHealthy() && id > lastRequestId_) {
        lastRequestId_ = id;
        JsonObjectConst drive = incoming["drive"].as<JsonObjectConst>();
        const char *action = drive["action"] | "";
        if (strlen(action) == 1 && drive["ms"].is<uint32_t>() &&
            drive["start"].is<uint32_t>() && drive["end"].is<uint32_t>()) {
          VoiceRequest request{action[0], drive["ms"].as<uint32_t>(),
                               drive["start"].as<uint32_t>(), drive["end"].as<uint32_t>(), id};
          if (xQueueSend(requests_, &request, 0) != pdTRUE) {
            request.action = 'S';
            xQueueOverwrite(requests_, &request);
          }
        }
      }
    }
    xQueueOverwrite(transcripts_, &transcript);
  }
}

void VoiceLink::onEvent(websockets::WebsocketsEvent event, String data) {
  (void)data;
  if (event == websockets::WebsocketsEvent::ConnectionClosed) {
#ifdef CYBERTRACK_DIALOGUE
    replies.discard();
#endif
    socketConnected_ = false;
    helloReceived_ = false;
    disconnectedEvent_ = true;
    nextConnectAt_ = millis() + kReconnectMs;
    discardQueuedPcm();
  }
}
}  // namespace cybertrack
