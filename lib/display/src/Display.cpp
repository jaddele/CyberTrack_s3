#include "Display.h"
#include "AudioMeter.h"

#include <string.h>

namespace cybertrack {
namespace {
const uint16_t kWhite = 0xFFFF;
const uint16_t kBlack = 0x0000;
const uint16_t kGreen = 0x07E0;
const uint16_t kBlue = 0x001F;
const uint16_t kGray = 0x7BEF;
}

Display::Display() : spi_(FSPI), panel_(&spi_) {}

void Display::Panel::begin(uint32_t frequency) {
  (void)frequency;
  Adafruit_ST7789::begin(1000000);
}

bool Display::begin() {
  spi_.begin(9, -1, 8, -1);  // D10 clock, D9 MOSI
  panel_.init(240, 240, SPI_MODE3);
  panel_.setRotation(2);
  panel_.setTextWrap(false);
  panel_.fillScreen(kBlack);
  chinese_.begin(panel_);
  chinese_.setFont(u8g2_font_wqy12_t_gb2312);
  chinese_.setFontDirection(0);
  chinese_.setFontMode(1);
  chinese_.setForegroundColor(kWhite);
  chinese_.setBackgroundColor(kBlack);

  snapshots_ = xQueueCreate(1, sizeof(Snapshot));
  if (!snapshots_) return false;
  return xTaskCreatePinnedToCore(taskEntry, "screen_refresh", 6144, this, 1,
                                 &taskHandle_, 0) == pdPASS;
}

void Display::show(const char *phase, uint8_t seconds, const char *connection,
                   const AudioDisplayStatus &audio,
                   const MotorDisplayStatus &motors,
                   const char *transcript, uint32_t nowMs,
                   const char *diagnosticStatus) {
  (void)nowMs;
  if (!snapshots_) return;
  Snapshot next = {};
  strlcpy(next.phase, phase ? phase : "STOPPED", sizeof(next.phase));
  strlcpy(next.connection, connection ? connection : "NO STATUS",
          sizeof(next.connection));
  strlcpy(next.transcript, transcript ? transcript : "", sizeof(next.transcript));
  strlcpy(next.diagnosticStatus, diagnosticStatus ? diagnosticStatus : "",
          sizeof(next.diagnosticStatus));
  next.seconds = seconds;
  next.audio = audio;
  next.motors = motors;
  xQueueOverwrite(snapshots_, &next);
}

void Display::showMotorDiagnostic(const char *phase, const char *label,
                                  const MotorDisplayStatus &motors) {
  if (!snapshots_) return;
  Snapshot next = {};
  next.motorOnly = true;
  strlcpy(next.phase, phase ? phase : "STOPPED", sizeof(next.phase));
  strlcpy(next.connection, label ? label : "MOTOR TEST", sizeof(next.connection));
  next.motors = motors;
  xQueueOverwrite(snapshots_, &next);
}

void Display::showStartupError(const char *message) {
  if (!snapshots_) return;
  Snapshot next = {};
  next.startupError = true;
  strlcpy(next.error, message ? message : "检查模块接线",
          sizeof(next.error));
  xQueueOverwrite(snapshots_, &next);
}

void Display::taskEntry(void *argument) {
  static_cast<Display *>(argument)->task();
}

void Display::task() {
  Snapshot incoming = {};
  for (;;) {
    if (xQueueReceive(snapshots_, &incoming, pdMS_TO_TICKS(250)) == pdTRUE) {
      render(incoming, !hasSnapshot_);
      ++renderedFrames_;
      lastSnapshot_ = incoming;
      hasSnapshot_ = true;
    } else if (hasSnapshot_ && !lastSnapshot_.startupError) {
      render(lastSnapshot_, false);  // Advances the transcript scroll.
      ++renderedFrames_;
    }
  }
}

void Display::render(const Snapshot &snapshot, bool force) {
  force = force || snapshot.motorOnly != lastSnapshot_.motorOnly ||
          (lastSnapshot_.startupError && !snapshot.startupError);
  const bool showError = snapshot.startupError;
  if (showError) {
    if (force || !lastSnapshot_.startupError ||
        strcmp(snapshot.error, lastSnapshot_.error) != 0) {
      panel_.fillScreen(kBlack);
      panel_.drawRect(0, 0, 240, 240, kWhite);
      panel_.setTextColor(kWhite);
      panel_.setTextSize(1);
      panel_.setCursor(10, 20);
      panel_.print("STARTUP FAILED - MOTORS STOPPED");
      chinese_.setCursor(10, 58);
      chinese_.print(snapshot.error);
    }
    return;
  }

  if (snapshot.motorOnly) {
    if (force) {
      panel_.fillScreen(kBlack);
      panel_.drawRect(0, 0, 240, 240, kWhite);
      panel_.setTextSize(1);
      panel_.setTextColor(kWhite);
      panel_.setCursor(10, 18);
      panel_.print("MOTOR DIAGNOSTIC");
    }
    if (force || strcmp(snapshot.phase, lastSnapshot_.phase) ||
        strcmp(snapshot.connection, lastSnapshot_.connection) ||
        memcmp(&snapshot.motors, &lastSnapshot_.motors, sizeof(snapshot.motors))) {
      panel_.fillRect(8, 29, 224, 110, kBlack);
      panel_.setCursor(10, 42); panel_.print(snapshot.connection);
      panel_.setCursor(10, 64); panel_.print(snapshot.phase);
      panel_.setCursor(10, 88); panel_.print("IN ");
      for (uint8_t i = 0; i < 4; ++i) {
        if (i) panel_.print("/");
        panel_.print(snapshot.motors.pwmDuty[i]);
      }
      panel_.setCursor(10, 110); panel_.print("PWM ");
      panel_.print(snapshot.motors.pwmFrequencyHz); panel_.print(" Hz");
    }
    return;
  }

  if (force || snapshot.startupError ||
      strcmp(snapshot.phase, lastSnapshot_.phase) != 0 ||
      snapshot.seconds != lastSnapshot_.seconds) {
    panel_.fillRect(6, 25, 228, 22, kBlack);
    panel_.setTextColor(kWhite);
    panel_.setTextSize(1);
    panel_.setCursor(10, 31);
    panel_.print(snapshot.phase);
    if (snapshot.seconds) {
      panel_.setCursor(202, 31);
      panel_.print(snapshot.seconds);
      panel_.print("s");
    }
  }
  if (force) {
    panel_.drawRect(0, 0, 240, 240, kWhite);
    panel_.setTextColor(kWhite);
    panel_.setTextSize(1);
    panel_.setCursor(10, 7);
    panel_.print("CYBERTRACK S3 - VOICE TEST");
    panel_.setCursor(10, 68);
    panel_.print("MIC AC");
    panel_.drawRect(44, 65, 184, 14, kGray);
    panel_.setCursor(10, 130);
    panel_.print("Recognized speech:");
    chinese_.setCursor(10, 153);
    chinese_.print("中文显示自检：你好，Jared");
  }

  if (force || strcmp(snapshot.connection, lastSnapshot_.connection) != 0) {
    panel_.fillRect(8, 49, 224, 15, kBlack);
    panel_.setTextColor(kWhite);
    panel_.setCursor(10, 53);
    panel_.print(snapshot.connection);
  }

  const bool audioTextChanged =
      force || snapshot.audio.acRms != lastSnapshot_.audio.acRms ||
      snapshot.audio.dcOffset != lastSnapshot_.audio.dcOffset;
  const bool countersChanged =
      force || snapshot.audio.frames != lastSnapshot_.audio.frames ||
      snapshot.audio.sentFrames != lastSnapshot_.audio.sentFrames ||
      snapshot.audio.recognized != lastSnapshot_.audio.recognized;
  const bool motorsChanged =
      force || snapshot.motors.left != lastSnapshot_.motors.left ||
      snapshot.motors.right != lastSnapshot_.motors.right ||
      snapshot.motors.pwmFrequencyHz != lastSnapshot_.motors.pwmFrequencyHz ||
      memcmp(snapshot.motors.pwmDuty, lastSnapshot_.motors.pwmDuty,
             sizeof(snapshot.motors.pwmDuty)) != 0 ||
      strcmp(snapshot.diagnosticStatus, lastSnapshot_.diagnosticStatus) != 0;

  if (audioTextChanged) {
    panel_.fillRect(8, 81, 224, 14, kBlack);
    panel_.setTextColor(kWhite);
    panel_.setTextSize(1);
    panel_.setCursor(10, 84);
    panel_.print("AC ");
    panel_.print(snapshot.audio.acRms);
    panel_.print(" DC ");
    panel_.print(snapshot.audio.dcOffset);
  }
  if (countersChanged) {
    panel_.fillRect(8, 96, 224, 14, kBlack);
    panel_.setTextColor(kWhite);
    panel_.setCursor(10, 99);
    panel_.print("MIC ");
    panel_.print(snapshot.audio.frames);
    panel_.print(" TX ");
    panel_.print(snapshot.audio.sentFrames);
    panel_.print(" TXT ");
    panel_.print(snapshot.audio.recognized);
  }
  if (motorsChanged) {
    panel_.fillRect(8, 111, 224, 15, kBlack);
    panel_.setTextColor(kWhite);
    panel_.setCursor(10, 114);
    if (snapshot.diagnosticStatus[0]) {
      panel_.print(snapshot.diagnosticStatus);
    } else {
    panel_.print("L ");
    panel_.print(static_cast<int>(snapshot.motors.left));
    panel_.print(" R ");
    panel_.print(static_cast<int>(snapshot.motors.right));
    panel_.print(" IN ");
    panel_.print(snapshot.motors.pwmDuty[0]);
    panel_.print("/");
    panel_.print(snapshot.motors.pwmDuty[1]);
    panel_.print("/");
    panel_.print(snapshot.motors.pwmDuty[2]);
    panel_.print("/");
    panel_.print(snapshot.motors.pwmDuty[3]);
    panel_.print(" ");
    panel_.print(snapshot.motors.pwmFrequencyHz);
    panel_.print("Hz");
    }
  }

  const uint32_t nowMs = millis();
  if (force || static_cast<uint32_t>(nowMs - lastMeterAt_) >= 200) {
    const uint16_t nextWidth = meterWidth(snapshot.audio.acRms, 180);
    if (nextWidth > meterWidth_) {
      panel_.fillRect(46 + meterWidth_, 67, nextWidth - meterWidth_, 10, kGreen);
    } else if (nextWidth < meterWidth_) {
      panel_.fillRect(46 + nextWidth, 67, meterWidth_ - nextWidth, 10, kBlack);
    }
    panel_.drawFastVLine(46 + meterWidth(40, 180), 65, 14, kBlue);
    meterWidth_ = nextWidth;
    lastMeterAt_ = nowMs;
  }

  drawTranscript(snapshot.transcript, force ||
                     strcmp(snapshot.transcript, lastSnapshot_.transcript) != 0,
                 nowMs);
}

void Display::drawTranscript(const char *text, bool force, uint32_t nowMs) {
  if (!text || !*text) text = "等待语音...";
  struct TextLine { char bytes[72]; } lines[12] = {};
  uint8_t lineCount = 1;
  uint16_t lineWidth = 0;
  size_t input = 0;
  while (text[input] && lineCount <= 12) {
    const uint8_t first = static_cast<uint8_t>(text[input]);
    uint8_t length = 1;
    uint8_t glyphWidth = 7;
    if ((first & 0xF8) == 0xF0) { length = 4; glyphWidth = 12; }
    else if ((first & 0xF0) == 0xE0) { length = 3; glyphWidth = 12; }
    else if ((first & 0xE0) == 0xC0) { length = 2; glyphWidth = 12; }
    if (text[input] == '\n' || lineWidth + glyphWidth > 216) {
      if (lineCount == 12) break;
      ++lineCount;
      lineWidth = 0;
      if (text[input] == '\n') { ++input; continue; }
    }
    size_t target = strlen(lines[lineCount - 1].bytes);
    if (target + length < sizeof(lines[0].bytes)) {
      memcpy(lines[lineCount - 1].bytes + target, text + input, length);
      lines[lineCount - 1].bytes[target + length] = '\0';
    }
    input += length;
    lineWidth += glyphWidth;
  }

  const uint8_t visibleLines = lineCount < 5 ? lineCount : 5;
  const uint8_t maxScroll = lineCount > visibleLines ? lineCount - visibleLines : 0;
  if (maxScroll && static_cast<uint32_t>(nowMs - lastScrollAt_) >= 1500) {
    scrollLine_ = scrollLine_ < maxScroll ? scrollLine_ + 1 : 0;
    lastScrollAt_ = nowMs;
    force = true;
  }
  if (!force) return;

  panel_.fillRect(6, 159, 228, 78, kBlack);
  for (uint8_t i = 0; i < visibleLines; ++i) {
    const uint8_t line = (scrollLine_ + i) % lineCount;
    chinese_.setCursor(10, 174 + i * 14);
    chinese_.print(lines[line].bytes);
  }
}
}  // namespace cybertrack
