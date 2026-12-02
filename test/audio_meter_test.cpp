#include <cassert>
#include "AudioMeter.h"
int main() {
  assert(cybertrack::meterWidth(0, 180) == 0);
  assert(cybertrack::meterWidth(3, 180) == 0);
  assert(cybertrack::meterWidth(8, 180) > 0);
  assert(cybertrack::meterWidth(32, 180) > cybertrack::meterWidth(8, 180));
  assert(cybertrack::meterWidth(32767, 180) == 180);
  assert(cybertrack::meterWidth(400, 180) > cybertrack::meterWidth(100, 180));
  assert(cybertrack::meterWidth(400, 180) > 60);
  assert(cybertrack::meterWidth(65535, 180) == 180);
}
