#include "src/QrProtocol.h"
#include <cassert>
#include <cstring>

int main() {
  using namespace pcb_camera;
  assert(validIdentifier("PCB-01", 6));
  assert(validIdentifier("\xe6\x9d\xbf\xe5\x8d\xa1-01", 9));
  assert(!validIdentifier("https://x", 9));
  assert(!validIdentifier("run motor", 9));
  assert(!validIdentifier("PCB\0hidden", 10));
  assert(!validIdentifier("\xc0\xaf", 2));
  assert(!validIdentifier("\xed\xa0\x80", 3));
  assert(!validIdentifier("\xf4\x90\x80\x80", 4));
  assert(!validIdentifier("\xe2\x80\xae", 3));
  assert(!validIdentifier("", 0));
  char longId[65];
  memset(longId, 'A', sizeof(longId));
  assert(!validIdentifier(longId, sizeof(longId)));
  assert(validIdentifier(longId, 64));
  assert(replyIsCurrent(42, true, 42));
  assert(!replyIsCurrent(42, true, 41));
  assert(!replyIsCurrent(42, false, 42));
  ServiceHealth health;
  assert(!health.ready(0));
  health.reply(Status::ok, 100);
  assert(health.ready(3599));
  assert(!health.ready(3600));
  health.reply(Status::invalidId, 4000);
  assert(health.ready(4001)); // Unsupported QR content never disables the pipeline.
  health.disconnect();
  assert(!health.ready(4002)); // Reconnecting Wi-Fi alone cannot restore health.
  health.reply(Status::noQr, 4003);
  assert(health.ready(4004));
  health.reply(Status::failure, 4005);
  assert(!health.ready(4006));
  health.reply(Status::ok, 0xffffff00U);
  assert(health.ready(0x100U));
  assert(!health.ready(0xffffff00U + 3500U));
}
