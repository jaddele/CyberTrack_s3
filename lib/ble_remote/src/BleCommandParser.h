#pragma once

#include <stddef.h>
#include <stdint.h>

#include "MotionController.h"

namespace cybertrack {

bool parseBleCommand(const char *data, size_t length,
                    MotionDirection &direction, uint8_t &speedLevel);

}  // namespace cybertrack
