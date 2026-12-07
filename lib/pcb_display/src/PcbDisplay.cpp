#include "PcbDisplay.h"
#include <math.h>
#include <string.h>

namespace cybertrack {
bool PcbDisplay::begin() {
  spi_.begin(9, -1, 8, -1);
  panel_.init(240, 240, SPI_MODE3);
  panel_.setRotation(2);
  panel_.fillScreen(0);
  panel_.setTextWrap(false);
  panel_.setTextSize(1);
  chinese_.begin(panel_);
  chinese_.setFont(u8g2_font_wqy12_t_gb2312);
  chinese_.setFontMode(1);
  chinese_.setForegroundColor(0xffff);
  chinese_.setBackgroundColor(0);
  queue_ = xQueueCreate(1, sizeof(PcbScreen));
  if (!queue_) return false;
  if (xTaskCreatePinnedToCore(entry, "pcb_screen", 6144, this, 1, nullptr, 0) != pdPASS) {
    vQueueDelete(queue_); queue_ = nullptr; return false;
  }
  return true; // SPI screen has no readback: physical pixels still need inspection.
}
void PcbDisplay::show(const PcbScreen &screen) {
  if (queue_) xQueueOverwrite(queue_, &screen);
}
void PcbDisplay::entry(void *self) { static_cast<PcbDisplay *>(self)->task(); }
void PcbDisplay::task() {
  PcbScreen screen;
  bool colorTestDrawn = false;
  for (;;) {
    if (xQueueReceive(queue_, &screen, pdMS_TO_TICKS(250)) == pdTRUE) {
      if (screen.colorTest) {
        if (!colorTestDrawn) renderColorTest();
        colorTestDrawn = true;
      } else {
        colorTestDrawn = false;
        render(screen);
      }
      // At 1MHz, a full redraw outlasts the producer's 250ms interval. The
      // mailbox may therefore never empty. Block for a tick after each frame
      // so IDLE0 can run and service the watchdog; taskYIELD() is insufficient
      // because the idle task has a lower priority than this display task.
      vTaskDelay(1);
    }
  }
}
void PcbDisplay::renderColorTest() {
  // Reinitialize after power has settled, then hold a single static frame.
  // Tests the same SPI pins/mode/clock without queue-driven UI redraws/fonts.
  panel_.init(240, 240, SPI_MODE3);
  panel_.setRotation(2);
  panel_.fillRect(0, 0, 120, 120, 0xf800);
  panel_.fillRect(120, 0, 120, 120, 0x07e0);
  panel_.fillRect(0, 120, 120, 120, 0x001f);
  panel_.fillRect(120, 120, 120, 120, 0xffff);
  panel_.drawRect(0, 0, 240, 240, 0);
}
void PcbDisplay::render(const PcbScreen &s) {
  // Small nonoverlapping bands; erase each before drawing (no stale digits).
  const char *rows[] = {s.title, s.phase, s.network, s.hardware};
  panel_.setTextColor(0xffff);
  for (unsigned i = 0; i < 4; ++i) {
    panel_.fillRect(0, i * 15, 240, 15, 0);
    panel_.setCursor(3, i * 15 + 3);
    char clipped[40]; strlcpy(clipped, rows[i], sizeof(clipped)); panel_.print(clipped);
  }
  panel_.fillRect(0, 60, 240, 48, 0);
  if (s.audio) {
    panel_.setCursor(3, 62); panel_.printf("AC %u DC %d", s.ac, s.dc);
    const float db = s.ac ? 20.0f * log10f(s.ac / 32768.0f) : -80.0f;
    const int width = constrain(static_cast<int>((db + 80) * 236 / 80), 0, 236);
    panel_.drawRect(1, 74, 238, 10, 0x7bef);
    if (width) panel_.fillRect(2, 75, width, 8, 0x07e0);
    panel_.setCursor(3, 91); panel_.printf("MIC %lu TX %lu TXT %lu",
        static_cast<unsigned long>(s.mic), static_cast<unsigned long>(s.tx),
        static_cast<unsigned long>(s.text));
  } else {
    panel_.setCursor(3, 67); panel_.print("MOTOR / INTERFACE TEST");
    panel_.setCursor(3, 84); panel_.print(s.hint);
  }
  panel_.fillRect(0, 108, 240, 132, 0);
  // QR gets its own two lines, speech five. Advance only at UTF-8 boundaries.
  auto text = [this](const char *input, int y, unsigned maxLines, unsigned scroll) {
    char lines[24][96] = {};
    unsigned line = 0, used = 0, width = 0;
    for (size_t i = 0; input[i] && line < 24;) {
      const unsigned char c = input[i];
      const unsigned n = c < 128 ? 1 : (c & 0xe0) == 0xc0 ? 2 : (c & 0xf0) == 0xe0 ? 3 : 4;
      if (strlen(input + i) < n) break;
      const unsigned glyph = c < 128 ? 7 : 12;
      if (c == '\n' || width + glyph > 230 || used + n >= 96) {
        ++line; used = width = 0;
        if (c == '\n') { ++i; continue; }
        if (line == 24) break;
      }
      memcpy(lines[line] + used, input + i, n);
      used += n; width += glyph; i += n;
    }
    const unsigned count = line < 24 ? line + 1 : 24;
    const unsigned first = count > maxLines ? scroll % (count - maxLines + 1) : 0;
    for (unsigned j = 0; j < maxLines && first + j < count; ++j) {
      chinese_.setCursor(3, y + j * 15); chinese_.print(lines[first + j]);
    }
  };
  text(s.qr, 120, 2, millis() / 1800);
  text(s.transcript[0] ? s.transcript : "等待测试", 158, 5, millis() / 1800);
}
}  // namespace cybertrack
