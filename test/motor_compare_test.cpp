#include <cassert>
#include "MotorCompare.h"
int main() {
  cybertrack::MotorCompare s;
  s.begin(0);
  assert(!s.update(9999).active);
  auto x = s.update(10000);
  assert(x.active && x.right && !x.pwm);
  assert(!s.update(20000).active);
  x = s.update(23000);
  assert(x.active && x.right && x.pwm);
  s.update(33000); x = s.update(36000);
  assert(x.active && !x.right && !x.pwm);
  s.update(46000); x = s.update(49000);
  assert(x.active && !x.right && x.pwm);
  x = s.update(59000);
  assert(x.done && !x.active);
  assert(s.update(90000).done);
}
