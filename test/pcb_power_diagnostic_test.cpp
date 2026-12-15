#include "PowerDiagnostic.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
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
  for (int gear = 0; gear < 3; ++gear) {
    for (char side : {'a', 'd'}) {
      for (bool longer : {false, true}) {
        const int duty = (gear + 1) * 85;
        const uint32_t runMs = longer ? 5000 : 650;
        assert(d.start(side + gear - (longer ? 'a' - 'A' : 0), 0));
        const auto waiting = d.update(2999, true);
        assert(!waiting.left && !waiting.right);
        const auto w = d.update(2999 + runMs, true);
        assert(w.left == (side == 'a' ? duty : 0) && w.right == (side == 'd' ? duty : 0));
        const auto stopped = d.update(3000 + runMs, true);
        assert(!stopped.left && !stopped.right && !d.active());
      }
    }
  }
  assert(d.start('g', 0) && d.update(3000, true).left == -255);
  d.stop();
  assert(d.start('h', 0) && d.update(3000, true).right == -255);
  std::puts("PCB power diagnostic passed");
}
