#pragma once
#include <stdint.h>

namespace cybertrack {
struct VoiceRequest {
  char action = 0;
  uint32_t duration = 0;
  uint32_t start = 0;  // Device time of first PCM frame
  uint32_t end = 0;    // Device time of final silence frame
  uint32_t id = 0;
};
}
