#pragma once
#include <stdint.h>
namespace cybertrack {
inline int16_t scaleAudioSample(int16_t sample, uint8_t percent) {
  return static_cast<int16_t>(static_cast<int32_t>(sample) * percent / 100);
}
}
