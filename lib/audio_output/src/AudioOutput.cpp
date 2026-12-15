#include "AudioOutput.h"
#include "AudioVolume.h"

#include "GreetingAudio.h"

namespace cybertrack {
namespace {
const i2s_port_t kSpeakerPort = I2S_NUM_1;
}

bool AudioOutput::begin(uint8_t volumePercent) {
  if (volumePercent > 100) return false;
  volumePercent_ = volumePercent;
  i2s_config_t config = {};
  config.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
  config.sample_rate = kGreetingSampleRate;
  config.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
  config.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
  config.communication_format = I2S_COMM_FORMAT_STAND_I2S;
  config.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
  config.dma_buf_count = 8;
  config.dma_buf_len = 320;
  config.use_apll = false;
  config.tx_desc_auto_clear = true;
  config.fixed_mclk = 0;
  if (i2s_driver_install(kSpeakerPort, &config, 0, nullptr) != ESP_OK) return false;

  i2s_pin_config_t pins = {};
  pins.bck_io_num = 6;  // D5 = BCLK
  pins.mck_io_num = I2S_PIN_NO_CHANGE;
  pins.ws_io_num = 43;  // D6 = LRCLK
  pins.data_out_num = 5;// D4 = DIN
  pins.data_in_num = -1;
  if (i2s_set_pin(kSpeakerPort, &pins) != ESP_OK ||
      i2s_set_clk(kSpeakerPort, kGreetingSampleRate,
                  I2S_BITS_PER_SAMPLE_16BIT, I2S_CHANNEL_STEREO) != ESP_OK) {
    i2s_driver_uninstall(kSpeakerPort);
    return false;
  }
  if (i2s_zero_dma_buffer(kSpeakerPort) != ESP_OK ||
      i2s_stop(kSpeakerPort) != ESP_OK) {
    i2s_driver_uninstall(kSpeakerPort);
    return false;
  }
  return xTaskCreatePinnedToCore(taskEntry, "speaker_playback", 4096, this, 1,
                                 &taskHandle_, 1) == pdPASS;
}

bool AudioOutput::requestGreeting(bool allowReplay) {
  const GreetingState current = state_;
  const bool finished = current == GreetingState::Done || current == GreetingState::Failed;
  if (!taskHandle_ || (current != GreetingState::Idle && !(allowReplay && finished))) return false;
  pcm_ = kGreetingPcm;
  count_ = kGreetingPcmCount;
  state_ = GreetingState::Queued;
  xTaskNotifyGive(taskHandle_);
  return true;
}

bool AudioOutput::requestReply(const int16_t *pcm, uint32_t count) {
  if (!taskHandle_ || !pcm || !count || state() != GreetingState::Done) return false;
  pcm_ = pcm;
  count_ = count;
  state_ = GreetingState::Queued;
  xTaskNotifyGive(taskHandle_);
  return true;
}

void AudioOutput::taskEntry(void *argument) {
  static_cast<AudioOutput *>(argument)->task();
}

void AudioOutput::task() {
  while (true) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    state_ = GreetingState::Playing;
    state_ = play(pcm_, count_) ? GreetingState::Done : GreetingState::Failed;
  }
}

bool AudioOutput::play(const int16_t *pcm, uint32_t length) {
  if (!length) return false;
  if (i2s_start(kSpeakerPort) != ESP_OK) return false;

  int16_t stereo[320 * 2];
  uint32_t offset = 0;
  bool completed = true;
  while (offset < length) {
    const uint32_t count = (length - offset < 320)
                               ? length - offset
                               : 320;
    for (uint32_t i = 0; i < count; ++i) {
      const int16_t sample = scaleAudioSample(pcm[offset + i], volumePercent_);
      stereo[i * 2] = sample;
      stereo[i * 2 + 1] = sample;
    }
    size_t bytesWritten = 0;
    if (i2s_write(kSpeakerPort, stereo, count * 2 * sizeof(int16_t),
                  &bytesWritten, pdMS_TO_TICKS(100)) != ESP_OK ||
        bytesWritten != count * 2 * sizeof(int16_t)) {
      completed = false;
      break;
    }
    offset += count;
    taskYIELD();
  }
  const bool muted = writeSilenceAndStop();
  return completed && muted;
}

bool AudioOutput::writeSilenceAndStop() {
  int16_t silence[320 * 2] = {};
  bool written = true;
  for (uint8_t block = 0; block < 8; ++block) {
    size_t bytesWritten = 0;
    if (i2s_write(kSpeakerPort, silence, sizeof(silence), &bytesWritten,
                  pdMS_TO_TICKS(100)) != ESP_OK ||
        bytesWritten != sizeof(silence)) {
      written = false;
      break;
    }
  }
  if (i2s_zero_dma_buffer(kSpeakerPort) != ESP_OK) written = false;
  if (i2s_stop(kSpeakerPort) != ESP_OK) written = false;
  return written;
}
}  // namespace cybertrack
