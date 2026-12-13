#include "AudioInput.h"

#include <math.h>

namespace cybertrack {
namespace {
const i2s_port_t kMicPort = I2S_NUM_0;
const size_t kFrameBytes = sizeof(int16_t) * kAudioFrameSamples;
}

bool AudioInput::begin() {
  frames_ = xQueueCreate(6, sizeof(AudioFrame));
  if (!frames_) return false;

  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_PDM);
  config.sample_rate = 16000;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_PCM_SHORT;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = kAudioFrameSamples;
  config.use_apll = false;
  config.tx_desc_auto_clear = false;
  config.fixed_mclk = 0;

  if (i2s_driver_install(kMicPort, &config, 0, nullptr) != ESP_OK) return false;
  i2s_pin_config_t pins = {};
  pins.bck_io_num = -1;
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.ws_io_num = 42;  // Legacy ESP32 I2S PDM receive clock
  pins.data_out_num = -1;
  pins.data_in_num = 41; // Sense PDM microphone data
  if (i2s_set_pin(kMicPort, &pins) != ESP_OK) {
    i2s_driver_uninstall(kMicPort);
    return false;
  }
  if (i2s_set_clk(kMicPort, 16000, I2S_BITS_PER_SAMPLE_16BIT,
                  I2S_CHANNEL_MONO) != ESP_OK) {
    i2s_driver_uninstall(kMicPort);
    return false;
  }

  ready_ = xTaskCreatePinnedToCore(taskEntry, "mic_capture", 4096, this, 2,
                                    nullptr, 1) == pdPASS;
  if (!ready_) i2s_driver_uninstall(kMicPort);
  return ready_;
}

bool AudioInput::receive(AudioFrame &frame) {
  return frames_ && xQueueReceive(frames_, &frame, 0) == pdTRUE;
}

void AudioInput::taskEntry(void *argument) {
  static_cast<AudioInput *>(argument)->task();
}

void AudioInput::task() {
  AudioFrame frame = {};
  while (true) {
    size_t bytesRead = 0;
    const esp_err_t result = i2s_read(kMicPort, frame.samples, kFrameBytes,
                                      &bytesRead, portMAX_DELAY);
    if (result != ESP_OK || bytesRead != kFrameBytes) continue;
    frame.capturedAt = millis();

    int64_t sumSamples = 0;
    for (size_t i = 0; i < kAudioFrameSamples; ++i) {
      sumSamples += frame.samples[i];
    }
    const int32_t dcOffset =
        static_cast<int32_t>(sumSamples / kAudioFrameSamples);
    uint64_t rawSumSquares = 0;
    uint64_t acSumSquares = 0;
    uint16_t clippedSamples = 0;
    for (size_t i = 0; i < kAudioFrameSamples; ++i) {
      const int32_t sample = frame.samples[i];
      const int64_t centered = sample - dcOffset;
      rawSumSquares += static_cast<uint64_t>(static_cast<int64_t>(sample) * sample);
      acSumSquares += static_cast<uint64_t>(centered * centered);
      if (sample >= 32760 || sample <= -32760) ++clippedSamples;
    }
    frame.rawRms = static_cast<uint16_t>(
        sqrtf(static_cast<float>(rawSumSquares / kAudioFrameSamples)));
    frame.acRms = static_cast<uint16_t>(
        sqrtf(static_cast<float>(acSumSquares / kAudioFrameSamples)));
    frame.dcOffset = static_cast<int16_t>(dcOffset);
    frame.clippedSamples = clippedSamples;
    ++framesCaptured_;
    if (xQueueSend(frames_, &frame, 0) != pdTRUE) ++droppedFrames_;
  }
}
}  // namespace cybertrack
