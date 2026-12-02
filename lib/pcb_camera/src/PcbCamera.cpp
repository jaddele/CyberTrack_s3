#include "PcbCamera.h"
#include "QrProtocol.h"
#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_camera.h>
#include <esp_timer.h>
#include <lwip/sockets.h>
#include <errno.h>
#include <cstring>

namespace pcb_camera {
namespace {
constexpr size_t kMaxJpeg = 65536;
constexpr uint32_t kNetworkMs = 2500, kResultAgeMs = 3500, kCaptureIntervalMs = 1000;
struct Message { char id[65]; Status status; uint32_t sequence; uint32_t at; };
QueueHandle_t results = nullptr;
TaskHandle_t worker = nullptr;
IPAddress address;
uint16_t servicePort;
portMUX_TYPE stateMux = portMUX_INITIALIZER_UNLOCKED;
Status current = Status::initializing;
uint32_t updatedAt = 0;
ServiceHealth health;

void setStatus(Status value) {
  portENTER_CRITICAL(&stateMux);
  current = value;
  updatedAt = millis();
  portEXIT_CRITICAL(&stateMux);
}

void publish(Status value, uint32_t sequence, const char* id = "") {
  Message message = {};
  message.status = value;
  message.sequence = sequence;
  message.at = millis();
  if (value == Status::ok) strlcpy(message.id, id, sizeof(message.id));
  portENTER_CRITICAL(&stateMux);
  health.reply(value, message.at);
  portEXIT_CRITICAL(&stateMux);
  setStatus(value);
  xQueueOverwrite(results, &message);
}

bool initializeCamera() {
  if (!psramFound()) return false;
  camera_config_t config = {};
  // Installed Arduino CameraWebServer CAMERA_MODEL_XIAO_ESP32S3 pin mapping.
  config.pin_pwdn = -1; config.pin_reset = -1;
  config.pin_xclk = 10; config.pin_sccb_sda = 40; config.pin_sccb_scl = 39;
  config.pin_d7 = 48; config.pin_d6 = 11; config.pin_d5 = 12; config.pin_d4 = 14;
  config.pin_d3 = 16; config.pin_d2 = 18; config.pin_d1 = 17; config.pin_d0 = 15;
  config.pin_vsync = 38; config.pin_href = 47; config.pin_pclk = 13;
  config.xclk_freq_hz = 20000000;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_QVGA;
  config.jpeg_quality = 12;
  config.fb_count = 2;  // Latest continuous frame; never send a seconds-old cached frame.
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;
  if (esp_camera_init(&config) == ESP_OK) return true;
  esp_camera_deinit();
  return false;
}

bool withinDeadline(uint32_t started) {
  return static_cast<uint32_t>(millis() - started) < kNetworkMs;
}

bool sendAll(int fd, const uint8_t* data, size_t length, uint32_t started) {
  while (length && withinDeadline(started)) {
    const int sent = ::send(fd, data, length, MSG_DONTWAIT);
    if (sent > 0) { data += sent; length -= sent; }
    else if (sent < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return false;
    else vTaskDelay(pdMS_TO_TICKS(5));
  }
  return length == 0;
}

Status upload(const camera_fb_t* frame, uint32_t sequence, char (&id)[65]) {
  id[0] = '\0';
  WiFiClient connection;
  const uint32_t started = millis();
  // Literal IPv4 avoids unbounded DNS retries. 500 ms connection deadline;
  // remaining send+receive work shares the absolute 2.5 second budget.
  if (!connection.connect(address, servicePort, 500)) return Status::notConnected;
  const int fd = connection.fd();
  char header[256];
  const int headerLength = snprintf(header, sizeof(header),
      "POST /qr HTTP/1.0\r\nHost: %s:%u\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\nX-Frame-Sequence: %lu\r\nConnection: close\r\n\r\n",
      address.toString().c_str(), servicePort, static_cast<unsigned>(frame->len), static_cast<unsigned long>(sequence));
  if (headerLength <= 0 || static_cast<size_t>(headerLength) >= sizeof(header) ||
      !sendAll(fd, reinterpret_cast<uint8_t*>(header), headerLength, started) ||
      !sendAll(fd, frame->buf, frame->len, started)) {
    connection.stop(); return Status::failure;
  }
  char reply[1536];
  size_t used = 0;
  bool complete = false;
  while (used < sizeof(reply) - 1 && withinDeadline(started)) {
    const int count = ::recv(fd, reply + used, sizeof(reply) - 1 - used, MSG_DONTWAIT);
    if (count > 0) used += count;
    else if (count == 0) { complete = true; break; }
    else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) break;
    else vTaskDelay(pdMS_TO_TICKS(5));
  }
  connection.stop();
  reply[used] = '\0';
  if (!complete || !withinDeadline(started) ||
      (strncmp(reply, "HTTP/1.0 200 ", 13) != 0 && strncmp(reply, "HTTP/1.1 200 ", 13) != 0)) return Status::failure;
  char* body = strstr(reply, "\r\n\r\n");
  if (!body || static_cast<size_t>(body + 4 - reply) > 1024) return Status::failure;
  body += 4;
  const size_t bodyLength = used - (body - reply);
  if (bodyLength == 0 || bodyLength > 512) return Status::failure;
  JsonDocument document;
  if (deserializeJson(document, body, bodyLength)) return Status::failure;
  if (!replyIsCurrent(sequence, document["sequence"].is<uint32_t>(), document["sequence"] | 0U)) return Status::failure;
  const JsonString responseStatus = document["status"].as<JsonString>();
  const JsonString value = document["id"].as<JsonString>();
  if (responseStatus.isNull() || value.isNull()) return Status::failure;
  if (responseStatus.size() == 5 && strcmp(responseStatus.c_str(), "no_qr") == 0 && value.size() == 0) return Status::noQr;
  if (responseStatus.size() == 10 && strcmp(responseStatus.c_str(), "invalid_id") == 0 && value.size() == 0) return Status::invalidId;
  if (responseStatus.size() != 2 || strcmp(responseStatus.c_str(), "ok") != 0 ||
      !validIdentifier(value.c_str(), value.size())) return Status::failure;
  strlcpy(id, value.c_str(), sizeof(id));
  return Status::ok;
}

void run(void*) {
  bool initialized = false;
  uint32_t sequence = 0;
  for (;;) {
    const uint32_t started = millis();
    xQueueReset(results);  // The next attempt always supersedes the previous ID.
    if (!initialized) {
      setStatus(Status::initializing);
      initialized = initializeCamera();
      if (!initialized) {
        publish(Status::failure, ++sequence);
        vTaskDelay(pdMS_TO_TICKS(5000));
        continue;
      }
    }
    if (WiFi.status() != WL_CONNECTED) {
      publish(Status::notConnected, ++sequence);
    } else {
      setStatus(Status::scanning);
      ++sequence;
      camera_fb_t* frame = esp_camera_fb_get();
      if (!frame) {
        esp_camera_deinit(); initialized = false;
        publish(Status::failure, sequence);
      } else {
        char id[65] = {};
        const int64_t capturedUs = static_cast<int64_t>(frame->timestamp.tv_sec) * 1000000 + frame->timestamp.tv_usec;
        const int64_t ageUs = esp_timer_get_time() - capturedUs;
        const Status outcome = frame->format == PIXFORMAT_JPEG && frame->len > 0 && frame->len <= kMaxJpeg &&
                               ageUs >= 0 && ageUs <= 500000 ? upload(frame, sequence, id) : Status::failure;
        esp_camera_fb_return(frame);  // Exactly one inflight frame, including error paths.
        publish(WiFi.status() == WL_CONNECTED ? outcome : Status::notConnected, sequence, id);
      }
    }
    const uint32_t elapsed = millis() - started;
    vTaskDelay(pdMS_TO_TICKS(elapsed < kCaptureIntervalMs ? kCaptureIntervalMs - elapsed : 1));
  }
}
}  // namespace

bool begin(const char* host, uint16_t port) {
  if (worker) return true;
  if (!host || port == 0 || !address.fromString(host)) { setStatus(Status::failure); return false; }
  servicePort = port;
  results = xQueueCreate(1, sizeof(Message));
  if (!results) { setStatus(Status::failure); return false; }
  setStatus(Status::initializing);
  if (xTaskCreatePinnedToCore(run, "pcb_qr", 8192, nullptr, 1, &worker, 0) != pdPASS) {
    vQueueDelete(results); results = nullptr; worker = nullptr;
    setStatus(Status::failure); return false;
  }
  return true;
}

void poll() {
  if (WiFi.status() != WL_CONNECTED && worker) {
    portENTER_CRITICAL(&stateMux);
    health.disconnect(); // Fast reconnect cannot reuse a reply from the old link.
    portEXIT_CRITICAL(&stateMux);
    setStatus(Status::notConnected);
    if (results) xQueueReset(results);
  }
}

bool takeResult(Result& result) {
  result.id = "";
  result.status = status();
  result.sequence = 0;
  Message message;
  if (!results || xQueueReceive(results, &message, 0) != pdTRUE) return false;
  if (static_cast<uint32_t>(millis() - message.at) > kResultAgeMs) return false;
  result.id = message.status == Status::ok ? message.id : "";
  result.status = message.status;
  result.sequence = message.sequence;
  return true;
}

Status status() {
  portENTER_CRITICAL(&stateMux);
  const Status value = current;
  const uint32_t at = updatedAt;
  portEXIT_CRITICAL(&stateMux);
  if (value == Status::ok && static_cast<uint32_t>(millis() - at) > kResultAgeMs) return Status::failure;
  return value;
}

bool serviceHealthy() {
  portENTER_CRITICAL(&stateMux);
  const bool ready = health.ready(millis());
  portEXIT_CRITICAL(&stateMux);
  return ready && WiFi.status() == WL_CONNECTED;
}

const char* statusName(Status value) {
  switch (value) {
    case Status::initializing: return "initializing";
    case Status::scanning: return "scanning";
    case Status::notConnected: return "not_connected";
    case Status::noQr: return "no_qr";
    case Status::invalidId: return "invalid_id";
    case Status::ok: return "ok";
    default: return "failure";
  }
}
}  // namespace pcb_camera
