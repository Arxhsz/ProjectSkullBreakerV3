// Project Skull Breaker v3 — screen savers. See include/saver.h.

#include "saver.h"
#include <Arduino.h>
#include <math.h>
#include "gen/assets.h"
#include "render.h"
#include "settings.h"
#include "splash.h"

namespace {
using rd::hex;
using rd::H;
using rd::W;

constexpr uint16_t BLACK = hex(0x000000);
constexpr uint32_t FRAME_MS = 40;

bool active = false;
uint8_t style = SAVER_SKULL;
uint32_t startMs = 0, nextFrame = 0;

// Small deterministic PRNG (no heap, same look every run).
uint32_t rng = 0x5B3A11u;
uint32_t rnd() {
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}
float rndf() { return (rnd() & 0xFFFF) / 65535.f; }

// -------------------------------------------------------------- Skull
// Held logo with pulsing bars. Drifts +-36 px over ~40 s so no pixel stays
// lit in one place (LCDs can still retain images).
void drawSkullSaver(uint32_t t) {
  const int dy = (int)(sinf(t * (2.f * (float)M_PI / 40000.f)) * 36.f);
  splashSaverRender(t, dy, accent565());
}

// ------------------------------------------------------------- Matrix
constexpr int MX_CW = 16, MX_RH = 18;
constexpr int MX_COLS = W / MX_CW, MX_ROWS = H / MX_RH + 1;
uint8_t mxGlyph[MX_COLS][MX_ROWS];
uint8_t mxLevel[MX_COLS][MX_ROWS]; // 0..255 brightness, decays every step
float mxHead[MX_COLS], mxSpeed[MX_COLS];
uint32_t mxLastStep = 0;
const char MX_CHARS[] = "0123456789ABCDEF<>/\\|=+*#$%&@?!";

void matrixReset() {
  for (int c = 0; c < MX_COLS; c++) {
    mxHead[c] = -rndf() * MX_ROWS;
    mxSpeed[c] = 0.25f + rndf() * 0.45f; // rows per step
    for (int r = 0; r < MX_ROWS; r++) {
      mxGlyph[c][r] = MX_CHARS[rnd() % (sizeof MX_CHARS - 1)];
      mxLevel[c][r] = 0;
    }
  }
}

void matrixStep() {
  for (int c = 0; c < MX_COLS; c++) {
    for (int r = 0; r < MX_ROWS; r++) mxLevel[c][r] = mxLevel[c][r] * 7 / 8;
    const int before = (int)mxHead[c];
    mxHead[c] += mxSpeed[c];
    const int now = (int)mxHead[c];
    for (int r = before + 1; r <= now; r++)
      if (r >= 0 && r < MX_ROWS) {
        mxLevel[c][r] = 255;
        mxGlyph[c][r] = MX_CHARS[rnd() % (sizeof MX_CHARS - 1)];
      }
    if (now > MX_ROWS + 12) { // trail gone: new drop
      mxHead[c] = -rndf() * 10.f;
      mxSpeed[c] = 0.25f + rndf() * 0.45f;
    }
    if ((rnd() & 31) == 0) { // a random glyph flickers
      int r = rnd() % MX_ROWS;
      mxGlyph[c][r] = MX_CHARS[rnd() % (sizeof MX_CHARS - 1)];
    }
  }
}

void drawMatrix(uint32_t t) {
  while (t - mxLastStep >= 60) {
    mxLastStep += 60;
    matrixStep();
  }
  rd::clear(BLACK);
  const uint16_t acc = accent565();
  char g[2] = {0, 0};
  for (int c = 0; c < MX_COLS; c++)
    for (int r = 0; r < MX_ROWS; r++) {
      const uint8_t lv = mxLevel[c][r];
      if (lv < 10) continue;
      g[0] = (char)mxGlyph[c][r];
      // Head glyph is near-white, the trail fades through the accent.
      const uint16_t col = lv > 240 ? rd::blend(hex(0xFFFFFF), acc, 170) : rd::blend(acc, BLACK, lv);
      rd::text(FONT_MONO, c * MX_CW + 3, r * MX_RH, g, col);
    }
}

// ---------------------------------------------------------- Starfield
constexpr int STARS = 150;
struct Star { float x, y, z; };
Star stars[STARS];

void starReset(Star &s, bool anyDepth) {
  s.x = (rndf() - 0.5f) * 2.f;
  s.y = (rndf() - 0.5f) * 2.f;
  s.z = anyDepth ? 0.05f + rndf() * 0.95f : 1.f;
}

void drawStars(uint32_t t) {
  static uint32_t last = 0;
  float dt = (t - last) / 1000.f;
  if (dt > 0.2f || dt < 0.f) dt = 0.04f;
  last = t;
  rd::clear(BLACK);
  const uint16_t acc = accent565();
  for (Star &s : stars) {
    s.z -= dt * 0.32f;
    const float sx = W / 2 + s.x / s.z * 150.f, sy = H / 2 + s.y / s.z * 150.f;
    if (s.z <= 0.04f || sx < -4 || sx > W + 4 || sy < -4 || sy > H + 4) {
      starReset(s, false);
      continue;
    }
    const float near = 1.f - s.z; // 0 far .. 1 close
    const float r = 0.5f + near * near * 2.4f;
    const uint8_t op = (uint8_t)(50 + near * 205);
    const uint16_t col = near > 0.75f ? hex(0xFFFFFF) : acc; // close = white
    // Motion streak toward the centre: where the star was a moment ago.
    const float pz = s.z + 0.07f;
    const float tx = W / 2 + s.x / pz * 150.f, ty = H / 2 + s.y / pz * 150.f;
    constexpr int TAIL = 6;
    for (int i = TAIL; i >= 1; i--) {
      const float k = (float)i / TAIL;
      rd::fillCircle(sx + (tx - sx) * k, sy + (ty - sy) * k, r * (1.f - 0.5f * k), col,
                     (uint8_t)(op * (1.f - k) * 0.6f));
    }
    rd::fillCircle(sx, sy, r, col, op);
  }
}

// --------------------------------------------------------------- Radar
constexpr int BLIPS = 7;
struct Blip { float a, r; uint32_t lit; };
Blip blips[BLIPS];

void drawRadar(uint32_t t) {
  rd::clear(BLACK);
  const uint16_t acc = accent565();
  const uint16_t dim = rd::blend(acc, BLACK, 70);
  const float cx = W / 2.f, cy = H / 2.f, R = 140.f;
  // Range rings (rd::arc spans must be < pi: draw quarters).
  for (int k = 1; k <= 4; k++)
    for (int q = 0; q < 4; q++)
      rd::arc(cx, cy, R * k / 4, 1.4f, q * (float)M_PI / 2, (q + 1) * (float)M_PI / 2, dim);
  rd::fillRect((int)(cx - R), (int)cy, (int)(2 * R), 1, dim);
  rd::fillRect((int)cx, (int)(cy - R), 1, (int)(2 * R), dim);

  const float TWO_PI_F = 2.f * (float)M_PI;
  const float sweep = fmodf(t * (TWO_PI_F / 3200.f), TWO_PI_F); // one turn / 3.2 s
  // Fading wedge behind the beam, per pixel: brightness falls off with
  // the angle behind the beam. Pixels far from the wedge are skipped with a
  // cheap dot-product test before atan2.
  constexpr float WEDGE = 0.9f;
  const float mid = sweep - WEDGE / 2, mc = cosf(mid), ms = sinf(mid);
  const float cosHalf = cosf(WEDGE / 2 + 0.05f);
  uint16_t *fb = rd::buffer();
  const int x0 = (int)(cx - R), y0 = (int)(cy - R), n = (int)(2 * R) + 1;
  rd::touch(x0, y0, n, n);
  for (int y = 0; y < n; y++) {
    const float vy = y0 + y + 0.5f - cy;
    uint16_t *row = fb + (y0 + y) * W + x0;
    for (int x = 0; x < n; x++) {
      const float vx = x0 + x + 0.5f - cx;
      const float d2 = vx * vx + vy * vy;
      if (d2 > R * R || d2 < 1.f) continue;
      const float dot = vx * mc + vy * ms;
      if (dot <= 0.f || dot * dot < cosHalf * cosHalf * d2) continue;
      float behind = sweep - atan2f(vy, vx);
      behind = fmodf(behind + 4.f * (float)M_PI, 2.f * (float)M_PI);
      if (behind > WEDGE) continue;
      const uint8_t op = (uint8_t)(95.f * (1.f - behind / WEDGE));
      row[x] = rd::blend(acc, row[x], op);
    }
  }
  // The beam itself.
  for (int i = 0; i <= 90; i++) {
    const float d = R * i / 90.f;
    rd::fillCircle(cx + cosf(sweep) * d, cy + sinf(sweep) * d, 1.3f, acc);
  }
  // Blips light up when the beam passes and fade over ~2.5 s.
  for (Blip &b : blips) {
    float diff = fmodf(sweep - b.a + TWO_PI_F, TWO_PI_F);
    if (diff < 0.08f && t - b.lit > 1000) b.lit = t;
    const uint32_t age = t - b.lit;
    if (age < 2500) {
      const float k = 1.f - age / 2500.f;
      const float x = cx + cosf(b.a) * b.r, y = cy + sinf(b.a) * b.r;
      rd::fillCircle(x, y, 7.f, acc, (uint8_t)(50 * k));
      rd::fillCircle(x, y, 3.2f, acc, (uint8_t)(255 * k));
    } else if (age > 6000) { // move it somewhere new, out of sight
      b.a = rndf() * TWO_PI_F;
      b.r = 25.f + rndf() * (R - 35.f);
      b.lit = t - 2600;
    }
  }
  rd::fillCircle(cx, cy, 3.f, acc);
  rd::textCentered(FONT_MONO, W / 2, (int)(cy + R + 26), "SCANNING", rd::blend(acc, BLACK, 150), 3);
}

} // namespace

void saverRenderFrame(uint32_t t) {
  switch (style) {
    case SAVER_MATRIX: drawMatrix(t); break;
    case SAVER_STARS: drawStars(t); break;
    case SAVER_RADAR: drawRadar(t); break;
    default: drawSkullSaver(t); break;
  }
}

void saverStart(bool preview) {
  if (settings.saver == SAVER_OFF && !preview) return;
  saverStartStyle(settings.saver == SAVER_OFF ? SAVER_SKULL : settings.saver);
}

void saverStartStyle(uint8_t st) {
  style = st > SAVER_OFF && st < SAVER_COUNT ? st : SAVER_SKULL;
  active = true;
  startMs = millis();
  nextFrame = 0;
  rng = 0x5B3A11u;
  matrixReset();
  mxLastStep = 0;
  for (Star &s : stars) starReset(s, true);
  for (Blip &b : blips) {
    b.a = rndf() * 2.f * (float)M_PI;
    b.r = 25.f + rndf() * 105.f;
    b.lit = 0x80000000u;
  }
  Serial.printf("saver: start (%s)\n", SAVER_NAMES[style]);
}

void saverStop() {
  if (!active) return;
  active = false;
  Serial.println("saver: stop");
}

bool saverActive() { return active; }

void saverTick() {
  if (!active) return;
  const uint32_t now = millis();
  if ((int32_t)(now - nextFrame) < 0) return;
  nextFrame = now + FRAME_MS;
  saverRenderFrame(now - startMs);
  rd::flush();
}
