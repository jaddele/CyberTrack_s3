#include "BleCommandParser.h"

namespace cybertrack {

bool parseBleCommand(const char *data, size_t length,
                     MotionDirection &direction, uint8_t &speedLevel) {
  if (data == 0) {
    return false;
  }

  if (length == 1 && data[0] == 'S') {
    direction = MotionDirection::Stop;
    speedLevel = 0;
    return true;
  }

  if (length != 2 || data[1] < '1' || data[1] > '3') {
    return false;
  }

  MotionDirection parsedDirection;
  switch (data[0]) {
    case 'F':
      parsedDirection = MotionDirection::Forward;
      break;
    case 'B':
      parsedDirection = MotionDirection::Reverse;
      break;
    case 'L':
      parsedDirection = MotionDirection::Left;
      break;
    case 'R':
      parsedDirection = MotionDirection::Right;
      break;
    default:
      return false;
  }

  direction = parsedDirection;
  speedLevel = static_cast<uint8_t>(data[1] - '0');
  return true;
}

}  // namespace cybertrack
