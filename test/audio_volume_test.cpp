#include <cassert>
#include "AudioVolume.h"
int main() {
  assert(cybertrack::scaleAudioSample(10000, 10) == 1000);
  assert(cybertrack::scaleAudioSample(10000, 40) == 4000);
  assert(cybertrack::scaleAudioSample(10000, 80) == 8000);
  assert(cybertrack::scaleAudioSample(32767, 80) == 26213);
  assert(cybertrack::scaleAudioSample(-32768, 80) == -26214);
  assert(cybertrack::scaleAudioSample(-32768, 40) == -13107);
  assert(cybertrack::scaleAudioSample(32767, 40) == 13106);
}
