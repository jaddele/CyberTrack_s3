#include "PowerDiagnostic.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
using namespace cybertrack;
int main() {
  PowerDiagnostic d;
  assert(!d.start('5', 0));
  for (char mode = '1'; mode <= '4'; ++mode) {
    const uint32_t start = UINT32_MAX - 1500;
    assert(d.start(mode, start));
    assert(!d.start('1', start));
    auto w = d.update(start + 2999, true);
    assert(!w.left && !w.right);
    w = d.update(start + 3000, true);
    assert(w.left == (mode == '2' ? 0 : 255));
    assert(w.right == (mode == '2' || mode == '3' ? 255 : 0));
    w = d.update(start + 3200, true);
    assert(w.right == (mode == '1' ? 0 : 255));
    w = d.update(start + 5000, true);
    assert(!w.left && !w.right && !d.active());
    assert(!d.update(start + 6000, true).left);
  }
  assert(d.start('3', 100));
  assert(!d.update(3100, false).left && !d.active());
  assert(d.start('3', 5000));
  d.stop();
  assert(!d.update(9000, true).right);
  std::puts("PCB power diagnostic passed");
}
