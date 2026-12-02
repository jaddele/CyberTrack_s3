#pragma once
#include <stdint.h>
#include <math.h>
namespace cybertrack {
// RMS displayed over a -80 to 0 dBFS range; does not alter audio samples.
inline uint16_t meterWidth(uint16_t rms, uint16_t width) {
  if (rms <= 3) return 0;
  if (rms >= 32767) return width;
  const float db = 20.0f * log10f(static_cast<float>(rms) / 32767.0f);
  if (db <= -80.0f) return 0;
  return static_cast<uint16_t>(width * (db + 80.0f) / 80.0f);
}
}
