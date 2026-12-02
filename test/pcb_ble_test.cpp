#include "PcbBleProtocol.h"

#include <cassert>
#include <cstring>
#include <initializer_list>

using cybertrack::PcbBleCommand;
using cybertrack::PcbBleCommandType;
using cybertrack::PcbBleInbox;
using cybertrack::parsePcbBleCommand;

static void expect(const PcbBleCommand &command, PcbBleCommandType type,
                   int left, int right, uint32_t timestamp = 0) {
  assert(command.type == type);
  assert(command.left == left);
  assert(command.right == right);
  assert(command.receivedAtMs == timestamp);
}

static void parser() {
  for (char direction : {'F', 'B', 'L', 'R'}) {
    for (char level = '1'; level <= '3'; ++level) {
      const char packet[] = {direction, level};
      PcbBleCommand command;
      assert(parsePcbBleCommand(packet, sizeof(packet), command));
      const int speed = (level - '0') * 85;
      expect(command, PcbBleCommandType::Drive,
             direction == 'B' || direction == 'L' ? -speed : speed,
             direction == 'B' || direction == 'R' ? -speed : speed);
    }
  }
  PcbBleCommand command;
  assert(parsePcbBleCommand("S", 1, command));
  expect(command, PcbBleCommandType::Stop, 0, 0);

  // Invalid input cannot mutate a previously parsed command or timestamp.
  const char *invalid[] = {"", "F", "B", "L", "R", "S1", "f1", "s",
                           "F0", "F4", "F9", "FF", "X1", " F1", "F1 ",
                           "F1\n", "S\r", "\tS", "F1F1", "S ", "12"};
  for (const char *packet : invalid) {
    command = {PcbBleCommandType::Drive, 85, 170, 321};
    assert(!parsePcbBleCommand(packet, std::strlen(packet), command));
    expect(command, PcbBleCommandType::Drive, 85, 170, 321);
  }
  assert(!parsePcbBleCommand(nullptr, 2, command));
  const char embeddedNull[] = {'F', '\0'};
  assert(!parsePcbBleCommand(embeddedNull, 2, command));
  const char extraNull[] = {'S', '\0'};
  assert(!parsePcbBleCommand(extraNull, 2, command));
}

static void queueAndStop() {
  PcbBleInbox inbox;
  PcbBleCommand command;
  assert(!inbox.connected());
  assert(!inbox.submit("F3", 2, 10));
  assert(!inbox.takeCommand(command));
  assert(!inbox.consumeDisconnect());
  inbox.onConnect();
  assert(inbox.connected());
  assert(!inbox.takeCommand(command));
  assert(inbox.submit("F1", 2, 20));
  assert(!inbox.submit("F4", 2, 999));
  assert(inbox.submit("L2", 2, 30));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Drive, 85, 85, 20);
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Drive, -170, 170, 30);
  assert(!inbox.takeCommand(command));

  assert(inbox.submit("F3", 2, 40));
  assert(inbox.submit("S", 1, 41));
  assert(!inbox.submit("F3", 2, 42));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Stop, 0, 0, 41);
  assert(!inbox.takeCommand(command));
  assert(inbox.submit("B3", 2, 43));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Drive, -255, -255, 43);
}

static void overflowFailsStopped() {
  PcbBleInbox inbox;
  PcbBleCommand command;
  inbox.onConnect();
  for (size_t i = 0; i < PcbBleInbox::kCapacity; ++i)
    assert(inbox.submit("F3", 2, static_cast<uint32_t>(i)));
  // Invalid traffic never triggers overflow or replaces an accepted command.
  assert(!inbox.submit("bad", 3, 98));
  assert(!inbox.submit("F2", 2, 99));
  assert(!inbox.submit("F1", 2, 100));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Stop, 0, 0, 99);
  assert(!inbox.takeCommand(command));

  // Ring wrap and recovery preserve order and source timestamps.
  for (uint32_t i = 0; i < 40; ++i) {
    assert(inbox.submit("R1", 2, i));
    assert(inbox.takeCommand(command));
    expect(command, PcbBleCommandType::Drive, 85, -85, i);
  }
  for (size_t i = 0; i < PcbBleInbox::kCapacity; ++i)
    assert(inbox.submit("F3", 2, 10));
  assert(inbox.submit("S", 1, 11));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Stop, 0, 0, 11);
  assert(!inbox.takeCommand(command));
}

static void disconnectSurvivesReconnect() {
  PcbBleInbox inbox;
  PcbBleCommand command;
  inbox.onConnect();
  assert(inbox.submit("F3", 2, 10));
  inbox.onDisconnect();
  assert(!inbox.connected());
  assert(!inbox.submit("F3", 2, 11));
  inbox.onConnect();
  assert(inbox.connected());
  assert(!inbox.submit("F3", 2, 12));
  assert(inbox.consumeDisconnect());
  assert(!inbox.consumeDisconnect());
  // Reading the convenience flag cannot consume the fail-stop event.
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Disconnect, 0, 0);
  assert(!inbox.takeCommand(command));
  assert(inbox.submit("F2", 2, 13));
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Drive, 170, 170, 13);

  inbox.onDisconnect();
  inbox.onConnect();
  inbox.onDisconnect();
  inbox.onConnect();
  assert(inbox.takeCommand(command));
  expect(command, PcbBleCommandType::Disconnect, 0, 0);
  assert(inbox.consumeDisconnect());
  assert(!inbox.takeCommand(command));

  // Source time is preserved through wrap; consumers use unsigned subtraction.
  assert(inbox.submit("F1", 2, UINT32_MAX - 10));
  assert(inbox.takeCommand(command));
  assert(static_cast<uint32_t>(740 - command.receivedAtMs) == 751);
}

int main() {
  parser();
  queueAndStop();
  overflowFailsStopped();
  disconnectSurvivesReconnect();
}
