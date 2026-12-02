#include <cassert>
#include <cstdint>
#include "PwmDiagnostic.h"

int main() {
  cybertrack::PwmDiagnostic s;
  s.begin(100);
  assert(s.update(100).duty == 0);
  auto a = s.update(10100);
  assert(a.active && a.right && a.duty == 100);
  assert(!s.update(11100).active);
  a = s.update(13100);
  assert(a.active && a.right && a.duty == 160);
  s.update(14100); a = s.update(16100);
  assert(a.active && a.right && a.duty == 255);
  s.update(17100); a = s.update(19100);
  assert(a.active && !a.right && a.duty == 100);
  s.update(20100); a = s.update(22100);
  assert(a.active && !a.right && a.duty == 160);
  s.update(23100); a = s.update(25100);
  assert(a.active && !a.right && a.duty == 255);
  a = s.update(26100);
  assert(a.done && !a.active && a.duty == 0);
  assert(s.update(30000).done);
  cybertrack::PwmDiagnostic wrap;
  wrap.begin(UINT32_MAX - 5000);
  assert(wrap.update(4999).active);
}
