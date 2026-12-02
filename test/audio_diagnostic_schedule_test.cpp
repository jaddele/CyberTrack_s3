#include <cassert>
#include <cstdint>
#include "AudioDiagnosticSchedule.h"
int main() {
  cybertrack::AudioDiagnosticSchedule schedule;
  schedule.begin(UINT32_MAX - 5000);
  assert(!schedule.takeGreeting(4998, true, true));
  assert(schedule.takeGreeting(4999, true, true));
  assert(!schedule.takeGreeting(15000, true, true));
  cybertrack::AudioDiagnosticSchedule failed;
  failed.begin(0);
  assert(!failed.takeGreeting(10000, true, false));
  assert(!failed.takeGreeting(20000, false, true));
}
