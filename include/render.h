// Project Skull Breaker v3 — framebuffer renderer.
//
// Everything is drawn into a 320x480 RGB565 "back" buffer in PSRAM. flush()
// compares it with a "front" copy (what the panel shows) and pushes only
// the changed pixels, in 16-row bands. So screens can simply redraw
// everything each time; only real changes cost SPI time.
//
// All shapes and text are anti-aliased (alpha-blended 8-bit coverage).

#pragma once
#include <Arduino_GFX_Library.h>
#include "gen/assets.h"

namespace rd {

constexpr int W = 320;
constexpr int H = 480;

// RGB888 hex -> RGB565, usable in constexpr color tables.
constexpr uint16_t hex(uint32_t c) {
  return ((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F);
}

// a = 0..255 (fg weight). Packed-channel blend, 5-bit alpha precision.
inline uint16_t blend(uint16_t fg, uint16_t bg, uint8_t a) {
  if (a >= 252) return fg;
  if (a < 4) return bg;
  uint32_t a5 = (a + 4) >> 3; // 0..32
  uint32_t b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81F;
  uint32_t f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81F;
  uint32_t r = ((((f - b) * a5) >> 5) + b) & 0x07E0F81F;
  return (uint16_t)((r >> 16) | r);
}

bool begin(Arduino_GFX *gfx); // allocates buffers in PSRAM; false if no memory
uint16_t *buffer();           // back buffer, row-major, W pixels per row
void touch(int x, int y, int w, int h); // mark area for the next flush()

void clear(uint16_t c);
void fillRect(int x, int y, int w, int h, uint16_t c);
void fillRoundRect(int x, int y, int w, int h, int r, uint16_t c);
void strokeRoundRect(int x, int y, int w, int h, int r, int t, uint16_t c);
void fillCircle(float cx, float cy, float r, uint16_t c, uint8_t opacity = 255);
// Round-capped arc. Angles in radians, screen coords (y down), a0 < a1.
void arc(float cx, float cy, float r, float thick, float a0, float a1,
         uint16_t c, uint8_t opacity = 255);
void mask(const AlphaMask &m, int x, int y, uint16_t c, uint8_t opacity = 255);
// Anti-aliased 1 px line (Xiaolin Wu). thick=2 draws a second line beside it.
void line(float x0, float y0, float x1, float y1, uint16_t c, uint8_t opacity = 255, int thick = 1);

int textWidth(const AAFont &f, const char *s, int tracking = 0);
// y = top of the text line (baseline = y + f.ascent). Returns end x.
int text(const AAFont &f, int x, int y, const char *s, uint16_t c, int tracking = 0);
void textCentered(const AAFont &f, int cx, int y, const char *s, uint16_t c, int tracking = 0);
void textRight(const AAFont &f, int rightX, int y, const char *s, uint16_t c);
inline int lineHeight(const AAFont &f) { return f.ascent + f.descent; }

void flush();    // push changed pixels to the panel
void flushAll(); // push everything (first frame)
// Background glitch self-heal: re-pushes one rotating band per call (rate-limited
// internally) so SPI-wire corruption the diff would otherwise freeze on the panel
// is repainted within ~1 s. Same pixels, so no visible change. Call every loop.
void heal();

// Debug: dump a region as run-length RGB565 over a stream (see
// tools/devscreen.py). fromBack=false dumps what is on the panel.
void dump(Stream &out, bool fromBack, int x, int y, int w, int h);

} // namespace rd
