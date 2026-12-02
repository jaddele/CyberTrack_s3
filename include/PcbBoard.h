#pragma once
#include <stdint.h>

// Source: BOM optimization netlist, 2026-11-27. These are GPIO numbers, not D labels.
namespace pcb_board {
constexpr int kPwmLeft = 1;   // D0 -> TB6612 PWMB -> J4
constexpr int kPwmRight = 2;  // D1 -> TB6612 PWMA -> J3
constexpr int kSda = 3;
constexpr int kScl = 4;
constexpr int kSpeakerData = 5;
constexpr int kSpeakerBclk = 6;
constexpr int kSpeakerWs = 43;
constexpr int kDisplayDc = 44;
constexpr int kDisplayReset = 7;
constexpr int kDisplayMosi = 8;
constexpr int kDisplayClock = 9;
constexpr int kMicData = 41;
constexpr int kMicClock = 42;
constexpr uint8_t kMcpAddress = 0x20;
constexpr uint8_t kRangeAddress = 0x29;
}  // namespace pcb_board
