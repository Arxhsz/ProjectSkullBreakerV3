// Project Skull Breaker v3 — screen savers. See include/saver.h.
//
// Speed: the panel is on a 40 MHz SPI bus, so a full-screen push costs
// ~60 ms (16 fps). Every saver therefore draws INCREMENTALLY: the first
// frame paints the whole screen, later frames erase only what they drew
// last time and draw the new state. rd::flush() then sends just the 16 px
// chunks that really changed.

#include "saver.h"
#include "ui.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <string.h>
#include <utility>
#include "gen/assets.h"
#include "render.h"
#include "settings.h"
#include "splash.h"

namespace {
using rd::hex;
using rd::H;
using rd::W;

constexpr uint16_t BLACK = hex(0x000000);
constexpr uint16_t WHITE = hex(0xFFFFFF);
constexpr uint16_t SKULL_BG = hex(0x0A0B0D); // same as the boot splash
constexpr uint32_t FRAME_MS = 16;            // cap ~60 fps
constexpr float PI_F = (float)M_PI, TWO_PI_F = 2.f * (float)M_PI;

bool active = false;
bool fresh = true; // next frame must paint the whole screen
uint8_t style = SAVER_SKULL;
uint32_t startMs = 0, nextFrame = 0, lastT = 0;

// Small deterministic PRNG (no heap, same look every run).
uint32_t rng = 0x5B3A11u;
uint32_t rnd() {
  rng ^= rng << 13;
  rng ^= rng >> 17;
  rng ^= rng << 5;
  return rng;
}
float rndf() { return (rnd() & 0xFFFF) / 65535.f; }
float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }

// ---------------------------------------------------- erase bookkeeping
// Boxes drawn last frame; erased (filled with BLACK) before the next one.
struct Box { int16_t x, y, w, h; };
constexpr int MAX_BOXES = 400;
Box boxes[2][MAX_BOXES];
int nBoxes[2] = {0, 0};
int cur = 0;

void mark(int x, int y, int w, int h) {
  if (nBoxes[cur] < MAX_BOXES) boxes[cur][nBoxes[cur]++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h};
}
void eraseBoxes() { // erase what the previous frame marked, start a new list
  const int prev = cur ^ 1;
  for (int i = 0; i < nBoxes[prev]; i++) {
    const Box &b = boxes[prev][i];
    rd::fillRect(b.x, b.y, b.w, b.h, BLACK);
  }
  nBoxes[prev] = 0;
}
void flipBoxes() { cur ^= 1; nBoxes[cur] = 0; }
void resetBoxes() { nBoxes[0] = nBoxes[1] = 0; cur = 0; }

void dot(float x, float y, float r, uint16_t c, uint8_t op) {
  rd::fillCircle(x, y, r, c, op);
  const int ir = (int)ceilf(r) + 2;
  mark((int)x - ir, (int)y - ir, 2 * ir + 1, 2 * ir + 1);
}

// Anti-aliased 1 px line (Xiaolin Wu), alpha fading a0 -> a1 along it.
// erase=true sets every pixel the same line would touch to BLACK, so a
// line can be removed exactly without clearing its whole bounding box.
void wuLine(float x0, float y0, float x1, float y1, uint16_t c, uint8_t a0, uint8_t a1, bool erase) {
  const bool steep = fabsf(y1 - y0) > fabsf(x1 - x0);
  if (steep) { std::swap(x0, y0); std::swap(x1, y1); }
  if (x0 > x1) { std::swap(x0, x1); std::swap(y0, y1); std::swap(a0, a1); }
  const float dx = x1 - x0, grad = dx < 0.001f ? 0.f : (y1 - y0) / dx;
  const int xs = (int)lroundf(x0), xe = (int)lroundf(x1);
  float y = y0 + grad * (xs - x0);
  const int n = xe - xs;
  uint16_t *fb = rd::buffer();
  int minX = W, minY = H, maxX = -1, maxY = -1;
  for (int x = xs; x <= xe; x++, y += grad) {
    const int yi = (int)floorf(y);
    const float f = y - yi;
    const float a = n ? a0 + (a1 - a0) * (float)(x - xs) / n : a0;
    for (int k = 0; k < 2; k++) {
      int px = steep ? yi + k : x, py = steep ? x : yi + k;
      if ((unsigned)px >= (unsigned)W || (unsigned)py >= (unsigned)H) continue;
      uint16_t &d = fb[py * W + px];
      if (erase) d = BLACK;
      else d = rd::blend(c, d, (uint8_t)(a * (k ? f : 1.f - f)));
      if (px < minX) minX = px;
      if (px > maxX) maxX = px;
      if (py < minY) minY = py;
      if (py > maxY) maxY = py;
    }
  }
  if (maxX >= 0) rd::touch(minX, minY, maxX - minX + 1, maxY - minY + 1);
}

// Lines drawn last frame, for exact erasing.
struct Seg { float x0, y0, x1, y1; };
constexpr int MAX_SEGS = 160;
Seg segs[2][MAX_SEGS];
int nSegs[2] = {0, 0};
void line(float x0, float y0, float x1, float y1, uint16_t c, uint8_t a0, uint8_t a1) {
  wuLine(x0, y0, x1, y1, c, a0, a1, false);
  if (nSegs[cur] < MAX_SEGS) segs[cur][nSegs[cur]++] = {x0, y0, x1, y1};
}
void eraseSegs() {
  const int prev = cur ^ 1;
  for (int i = 0; i < nSegs[prev]; i++) {
    const Seg &s = segs[prev][i];
    wuLine(s.x0, s.y0, s.x1, s.y1, BLACK, 255, 255, true);
  }
  nSegs[prev] = 0;
}
void flipAll() { // end of frame: this frame's marks become "previous"
  cur ^= 1;
  nBoxes[cur] = 0;
  nSegs[cur] = 0;
}

// =============================================================== Skull
// Held logo with pulsing bars. Moves 1 px every 2 s up and down (+-30 px)
// so nothing sits still long enough to burn in.
void frameSkull(uint32_t t) {
  static int lastDy = 1000;
  if (fresh) { rd::clear(SKULL_BG); lastDy = 1000; }
  const int step = (int)(t / 2000) % 120; // triangle wave 0..60..0
  const int dy = (step < 60 ? step : 120 - step) - 30;
  splashSaverRender(t, dy, accent565(), dy != lastDy);
  lastDy = dy;
}

// ============================================================== Matrix
// Each cell is redrawn only when its brightness bucket or glyph changes.
constexpr int MX_CW = 16, MX_RH = 18;
constexpr int MX_COLS = W / MX_CW, MX_ROWS = H / MX_RH + 1;
uint8_t mxGlyph[MX_COLS][MX_ROWS], mxLevel[MX_COLS][MX_ROWS];
uint8_t mxDrawn[MX_COLS][MX_ROWS], mxDrawnGlyph[MX_COLS][MX_ROWS];
float mxHead[MX_COLS], mxSpeed[MX_COLS];
uint32_t mxLastStep = 0;
const char MX_CHARS[] = "0123456789ABCDEF<>/\\|=+*#$%&@?!";
char mxChar() { return MX_CHARS[rnd() % (sizeof MX_CHARS - 1)]; }

void matrixReset() {
  for (int c = 0; c < MX_COLS; c++) {
    mxHead[c] = -rndf() * MX_ROWS;
    mxSpeed[c] = 0.16f + rndf() * 0.3f; // rows per 30 ms step
    for (int r = 0; r < MX_ROWS; r++) {
      mxGlyph[c][r] = mxChar();
      mxLevel[c][r] = mxDrawn[c][r] = 0;
    }
  }
  mxLastStep = 0;
}

void matrixStep() {
  for (int c = 0; c < MX_COLS; c++) {
    for (int r = 0; r < MX_ROWS; r++) mxLevel[c][r] = mxLevel[c][r] * 15 / 16;
    const int before = (int)mxHead[c];
    mxHead[c] += mxSpeed[c];
    const int now = (int)mxHead[c];
    for (int r = before + 1; r <= now; r++)
      if (r >= 0 && r < MX_ROWS) {
        mxLevel[c][r] = 255;
        mxGlyph[c][r] = mxChar();
      }
    if (now > MX_ROWS + 14) { // trail gone: new drop
      mxHead[c] = -rndf() * 12.f;
      mxSpeed[c] = 0.16f + rndf() * 0.3f;
    }
    if ((rnd() & 63) == 0) { // a lit glyph flickers
      const int r = rnd() % MX_ROWS;
      if (mxLevel[c][r] > 40) mxGlyph[c][r] = mxChar();
    }
  }
}

void frameMatrix(uint32_t t) {
  if (fresh) rd::clear(BLACK);
  while (t - mxLastStep >= 30) {
    mxLastStep += 30;
    matrixStep();
  }
  const uint16_t acc = accent565();
  char g[2] = {0, 0};
  for (int c = 0; c < MX_COLS; c++)
    for (int r = 0; r < MX_ROWS; r++) {
      const uint8_t lv = mxLevel[c][r];
      // 9 visible steps: 0 = off, 8 = the white-hot head.
      const uint8_t b = lv > 245 ? 8 : (lv < 14 ? 0 : 1 + (lv - 14) / 33);
      if (b == mxDrawn[c][r] && (b == 0 || mxGlyph[c][r] == mxDrawnGlyph[c][r]) && !fresh) continue;
      const int x = c * MX_CW, y = r * MX_RH;
      rd::fillRect(x, y, MX_CW, MX_RH, BLACK);
      if (b) {
        g[0] = (char)mxGlyph[c][r];
        const uint16_t col = b == 8 ? rd::blend(WHITE, acc, 170) : rd::blend(acc, BLACK, 30 + b * 32);
        rd::text(FONT_MONO, x + 3, y, g, col);
      }
      mxDrawn[c][r] = b;
      mxDrawnGlyph[c][r] = mxGlyph[c][r];
    }
}

// =========================================================== Starfield
constexpr int STARS = 95;
struct Star { float x, y, z; };
Star stars[STARS];

void starReset(Star &s, bool anyDepth) {
  s.x = (rndf() - 0.5f) * 2.f;
  s.y = (rndf() - 0.5f) * 2.f;
  s.z = anyDepth ? 0.05f + rndf() * 0.95f : 1.f;
}

float frameDt(uint32_t t) {
  float dt = (t - lastT) / 1000.f;
  lastT = t;
  return (dt > 0.1f || dt < 0.f) ? 0.016f : dt;
}

void frameStars(uint32_t t) {
  if (fresh) rd::clear(BLACK);
  const float dt = frameDt(t);
  eraseBoxes();
  eraseSegs();
  const uint16_t acc = accent565();
  for (Star &s : stars) {
    s.z -= dt * 0.32f;
    if (s.z <= 0.04f) { starReset(s, false); continue; }
    const float sx = W / 2 + s.x / s.z * 150.f, sy = H / 2 + s.y / s.z * 150.f;
    if (sx < -4 || sx > W + 4 || sy < -4 || sy > H + 4) { starReset(s, false); continue; }
    const float near = 1.f - s.z; // 0 far .. 1 close
    const uint16_t col = near > 0.75f ? WHITE : acc;
    const uint8_t op = (uint8_t)(50 + near * 205);
    if (near < 0.4f) { // far: one crisp pixel, changes only when it moves a whole pixel
      const int ix = (int)sx, iy = (int)sy;
      rd::fillRect(ix, iy, 1, 1, rd::blend(col, BLACK, (uint8_t)(op & 0xE0)));
      mark(ix, iy, 1, 1);
      continue;
    }
    if (near > 0.45f) { // a short streak toward the centre
      const float pz = s.z + 0.035f;
      line(sx, sy, W / 2 + s.x / pz * 150.f, H / 2 + s.y / pz * 150.f, col, op, 0);
    }
    dot(sx, sy, 0.5f + near * near * 2.2f, col, op);
  }
  flipAll();
}

// =============================================================== Radar
// Static rings are drawn once and kept in a PSRAM copy (radarBg). Each
// frame only the pixels near the sweep are recomputed, from a per-pixel
// angle table (radarAng, 256 steps per turn, 255 = outside the disc).
constexpr int RAD_R = 140, RAD_N = 2 * RAD_R + 1;
constexpr int RAD_CX = W / 2, RAD_CY = H / 2;
constexpr int RAD_X0 = RAD_CX - RAD_R, RAD_Y0 = RAD_CY - RAD_R;
uint8_t *radarAng = nullptr;  // RAD_N * RAD_N
uint16_t *radarBg = nullptr;  // RAD_N * RAD_N
constexpr int BLIPS = 7;
struct Blip { float a, r; uint32_t lit; };
Blip blips[BLIPS];
constexpr int WEDGE_STEPS = 40; // ~56 degrees of fading trail

bool radarAlloc() {
  if (radarAng) return true;
  radarAng = (uint8_t *)heap_caps_malloc(RAD_N * RAD_N, MALLOC_CAP_SPIRAM);
  radarBg = (uint16_t *)heap_caps_malloc(RAD_N * RAD_N * 2, MALLOC_CAP_SPIRAM);
  if (!radarAng || !radarBg) return false;
  for (int y = 0; y < RAD_N; y++)
    for (int x = 0; x < RAD_N; x++) {
      const float vx = x - RAD_R, vy = y - RAD_R;
      uint8_t a = 255;
      if (vx * vx + vy * vy <= (float)RAD_R * RAD_R) {
        float ang = atan2f(vy, vx);
        if (ang < 0) ang += TWO_PI_F;
        a = (uint8_t)((int)(ang * 254.99f / TWO_PI_F) % 255); // 0..254
      }
      radarAng[y * RAD_N + x] = a;
    }
  return true;
}

void restoreBg(int x, int y, int w, int h) { // screen rect -> background copy
  if (x < RAD_X0) { w -= RAD_X0 - x; x = RAD_X0; }
  if (y < RAD_Y0) { h -= RAD_Y0 - y; y = RAD_Y0; }
  if (x + w > RAD_X0 + RAD_N) w = RAD_X0 + RAD_N - x;
  if (y + h > RAD_Y0 + RAD_N) h = RAD_Y0 + RAD_N - y;
  if (w <= 0 || h <= 0) return;
  uint16_t *fb = rd::buffer();
  for (int j = 0; j < h; j++)
    memcpy(fb + (y + j) * W + x, radarBg + (y - RAD_Y0 + j) * RAD_N + (x - RAD_X0), w * 2);
  rd::touch(x, y, w, h);
}

void frameRadar(uint32_t t) {
  const uint16_t acc = accent565();
  if (fresh) {
    rd::clear(BLACK);
    const uint16_t dim = rd::blend(acc, BLACK, 70);
    for (int k = 1; k <= 4; k++) // range rings (rd::arc spans must be < pi)
      for (int q = 0; q < 4; q++)
        rd::arc(RAD_CX, RAD_CY, RAD_R * k / 4.f - 1, 1.4f, q * PI_F / 2, (q + 1) * PI_F / 2, dim);
    rd::fillRect(RAD_CX - RAD_R + 2, RAD_CY, 2 * RAD_R - 4, 1, dim);
    rd::fillRect(RAD_CX, RAD_CY - RAD_R + 2, 1, 2 * RAD_R - 4, dim);
    rd::textCentered(FONT_MONO, W / 2, RAD_CY + RAD_R + 26, "SCANNING", rd::blend(acc, BLACK, 150), 3);
    uint16_t *fb = rd::buffer();
    for (int y = 0; y < RAD_N; y++)
      memcpy(radarBg + y * RAD_N, fb + (RAD_Y0 + y) * W + RAD_X0, RAD_N * 2);
  }
  // 1) put back the background under last frame's blips + centre
  const int prev = cur ^ 1;
  for (int i = 0; i < nBoxes[prev]; i++) {
    const Box &b = boxes[prev][i];
    restoreBg(b.x, b.y, b.w, b.h);
  }
  nBoxes[prev] = 0;
  restoreBg(RAD_CX - 16, RAD_CY - 16, 33, 33);

  // 2) sweep wedge: recompute pixels within the trail (plus a margin on
  //    both sides so last frame's beam and trail end are cleaned up).
  const float sweep = fmodf(t * (TWO_PI_F / 3200.f), TWO_PI_F); // 1 turn / 3.2 s
  const int sw = (int)(sweep * 255.f / TWO_PI_F);
  uint16_t *fb = rd::buffer();
  for (int y = 0; y < RAD_N; y++) {
    const uint8_t *ang = radarAng + y * RAD_N;
    const uint16_t *bg = radarBg + y * RAD_N;
    uint16_t *dst = fb + (RAD_Y0 + y) * W + RAD_X0;
    for (int x = 0; x < RAD_N; x++) {
      const uint8_t a = ang[x];
      if (a == 255) continue;
      int d = sw - a;
      if (d < 0) d += 255;
      if (d > WEDGE_STEPS + 8 && d < 250) continue; // untouched this frame
      // Trail fades in 10 flat steps: only step edges change per frame,
      // which keeps the pixels sent to the panel (and so FPS) in check.
      dst[x] = d <= WEDGE_STEPS && d < 250 ? rd::blend(acc, bg[x], (uint8_t)(100 - (d / 4) * 10)) : bg[x];
    }
  }
  rd::touch(RAD_X0, RAD_Y0, RAD_N, RAD_N);

  // 3) beam (2 px) and blips on top
  const float bx = RAD_CX + cosf(sweep) * (RAD_R - 2), by = RAD_CY + sinf(sweep) * (RAD_R - 2);
  wuLine(RAD_CX, RAD_CY, bx, by, acc, 255, 255, false);
  wuLine(RAD_CX + 0.6f * -sinf(sweep), RAD_CY + 0.6f * cosf(sweep), bx, by, acc, 255, 160, false);
  for (Blip &b : blips) {
    const float diff = fmodf(sweep - b.a + TWO_PI_F, TWO_PI_F);
    if (diff < 0.08f && t - b.lit > 1000) b.lit = t;
    const uint32_t age = t - b.lit;
    if (age < 2500) {
      const float k = 1.f - age / 2500.f;
      const float x = RAD_CX + cosf(b.a) * b.r, y = RAD_CY + sinf(b.a) * b.r;
      rd::fillCircle(x, y, 7.f, acc, (uint8_t)(50 * k));
      rd::fillCircle(x, y, 3.2f, acc, (uint8_t)(255 * k));
      mark((int)x - 9, (int)y - 9, 19, 19);
    } else if (age > 6000) { // move it somewhere new, out of sight
      b.a = rndf() * TWO_PI_F;
      b.r = 25.f + rndf() * (RAD_R - 35.f);
      b.lit = t - 2600;
    }
  }
  rd::fillCircle(RAD_CX, RAD_CY, 3.f, acc);
  flipAll();
}

// ========================================================== Hyperspace
// Cruise between stars, then the jump: streaks stretch out from the
// centre into long lines, hold, and snap back. Loops every 9 s.
constexpr int HYPER = 85;
Star hstars[HYPER];

// Speed wanders: every 1.5-4 s a new random target (crawl .. full jump),
// eased toward so speed-ups and slow-downs are smooth.
float hyperV = 0.05f, hyperTarget = 0.05f;
uint32_t hyperNextChange = 0;

void frameHyper(uint32_t t) {
  if (fresh) rd::clear(BLACK);
  const float dt = frameDt(t);
  eraseBoxes();
  eraseSegs();
  if (fresh || (int32_t)(t - hyperNextChange) >= 0) {
    const float picks[] = {0.03f, 0.12f, 0.35f, 0.7f, 1.25f};
    float next;
    do next = picks[rnd() % 5]; while (next == hyperTarget);
    hyperTarget = next;
    hyperNextChange = t + 1500 + rnd() % 2500;
  }
  hyperV += (hyperTarget - hyperV) * clamp01(dt * 1.6f); // ease ~0.6 s
  const float v = hyperV;
  const uint16_t acc = accent565();
  for (Star &s : hstars) {
    s.z -= dt * (0.18f + v * 0.9f);
    if (s.z <= 0.03f) { starReset(s, false); continue; }
    const float px = W / 2 + s.x / s.z * 120.f, py = H / 2 + s.y / s.z * 120.f;
    if (px < -40 || px > W + 40 || py < -40 || py > H + 40) { starReset(s, false); continue; }
    const float near = 1.f - s.z;
    const float tz = s.z + 0.02f + v * 0.35f; // tail end, deeper = longer streak
    const float qx = W / 2 + s.x / tz * 120.f, qy = H / 2 + s.y / tz * 120.f;
    const uint16_t col = v > 0.5f ? rd::blend(WHITE, acc, 150) : (near > 0.7f ? WHITE : acc);
    const uint8_t op = (uint8_t)(70 + near * 185);
    if (fabsf(px - qx) + fabsf(py - qy) > 1.5f) line(px, py, qx, qy, col, op, 0);
    else dot(px, py, 0.6f + near * 1.4f, col, op);
  }
  flipAll();
}

// ========================================================= Pixel Drift
// Chunky square "pixels" drift slowly upward-right in three depth layers,
// fading in and out. Only the squares that moved are redrawn.
constexpr int DRIFT = 90;
struct Px { float x, y, vx, vy, phase, rate; uint8_t size, layer; int16_t dx, dy; uint8_t dc; };
Px pxs[DRIFT];

void driftReset(Px &p, bool anywhere) {
  p.layer = rnd() % 3;
  p.size = (uint8_t)(4 + p.layer * 4); // 4, 8, 12 px
  const float sp = 6.f + p.layer * 9.f; // px / s, near layers faster
  const float ang = -0.6f + rndf() * 0.5f; // up and to the right
  p.vx = cosf(ang) * sp;
  p.vy = sinf(ang) * sp;
  p.x = anywhere ? rndf() * W : -p.size - rndf() * 40.f;
  p.y = anywhere ? rndf() * H : rndf() * (H + 120.f);
  if (!anywhere && rnd() & 1) { p.x = rndf() * W; p.y = H + rndf() * 40.f; }
  p.phase = rndf() * TWO_PI_F;
  p.rate = 0.4f + rndf() * 1.2f;
  p.dx = -1000;
}

void frameDrift(uint32_t t) {
  if (fresh) rd::clear(BLACK);
  const float dt = frameDt(t);
  const uint16_t acc = accent565();
  for (Px &p : pxs) {
    p.x += p.vx * dt;
    p.y += p.vy * dt;
    p.phase += p.rate * dt;
    if (p.x > W + 20 || p.y < -20) driftReset(p, false);
    // brightness: depth + a slow twinkle, quantised so it redraws rarely
    const float tw = 0.55f + 0.45f * sinf(p.phase);
    const uint8_t level = (uint8_t)(8 * (0.25f + 0.25f * p.layer) * tw + 0.5f); // 0..8
    const int ix = (int)p.x, iy = (int)p.y;
    if (!fresh && ix == p.dx && iy == p.dy && level == p.dc) continue;
    if (p.dx != -1000) rd::fillRect(p.dx, p.dy, p.size, p.size, BLACK);
    p.dx = ix; p.dy = iy; p.dc = level;
  }
  // draw after all erases so overlapping squares stay intact
  for (Px &p : pxs) {
    if (p.dc == 0) continue;
    const uint16_t col = p.layer == 2 && p.dc >= 6 ? rd::blend(WHITE, acc, 90) : rd::blend(acc, BLACK, p.dc * 31);
    rd::fillRect(p.dx, p.dy, p.size, p.size, col);
  }
}

// ============================================================== Bounce
// The skull glides around and bounces off the edges, changing color on
// every wall hit.
float bx, by, bvx, bvy;
uint8_t bounceColor = 0;
int bLastX = -1000, bLastY = 0;

void frameBounce(uint32_t t) {
  const AlphaMask &m = LOGO_MID;
  if (fresh) rd::clear(BLACK);
  const float dt = frameDt(t);
  bx += bvx * dt;
  by += bvy * dt;
  bool hit = false;
  if (bx < 0) { bx = 0; bvx = fabsf(bvx); hit = true; }
  if (bx > W - m.w) { bx = W - m.w; bvx = -fabsf(bvx); hit = true; }
  if (by < 0) { by = 0; bvy = fabsf(bvy); hit = true; }
  if (by > H - m.h) { by = H - m.h; bvy = -fabsf(bvy); hit = true; }
  if (hit) bounceColor = (bounceColor + 1) % THEME_COUNT;
  const int ix = (int)bx, iy = (int)by;
  if (!fresh && ix == bLastX && iy == bLastY && !hit) return;
  if (bLastX != -1000) rd::fillRect(bLastX, bLastY, m.w, m.h, BLACK);
  const uint16_t col = bounceColor == 0 ? accent565() : hex(THEMES[(settings.theme + bounceColor) % THEME_COUNT].rgb);
  rd::mask(m, ix, iy, col);
  bLastX = ix;
  bLastY = iy;
}

// ========================================================== Retro Grid
// Sun on the horizon (drawn once) over a perspective grid scrolling
// toward the viewer. Only the grid area is redrawn.
constexpr int HORIZON = 250;
float gridPhase = 0;
uint16_t *gridFloor = nullptr; // static floor (rows HORIZON..H) in PSRAM
uint8_t gridRows[2][(H - HORIZON) / 8 + 1]; // bitset: rows with a moving line

void frameGrid(uint32_t t) {
  const uint16_t acc = accent565();
  const uint16_t dim = rd::blend(acc, BLACK, 150);
  if (fresh) {
    rd::clear(BLACK);
    // Sun: disc with horizontal cut-outs getting thicker toward the bottom.
    const float cx = W / 2.f, cy = HORIZON - 6.f, r = 92.f;
    rd::fillCircle(cx, cy, r, acc);
    for (int k = 0; k < 6; k++) { // slats get thicker toward the horizon
      const int y = (int)(cy - 52 + k * 10), h = 1 + k;
      rd::fillRect(0, y, W, h, BLACK);
    }
    rd::fillRect(0, HORIZON - 1, W, H - HORIZON + 1, BLACK); // sun sets behind the floor
    rd::textCentered(FONT_MONO, W / 2, 40, "SKULL BREAKER", rd::blend(acc, BLACK, 120), 4);
  }
  const float dt = frameDt(t);
  gridPhase = fmodf(gridPhase + dt * 0.9f, 1.f);
  uint16_t *fb = rd::buffer();
  if (fresh) { // static floor: horizon + converging lines, kept in PSRAM
    rd::fillRect(0, HORIZON, W, H - HORIZON, BLACK);
    rd::fillRect(0, HORIZON, W, 2, acc);
    for (int k = -9; k <= 9; k++)
      wuLine(W / 2.f + k * 6.f, HORIZON + 2, W / 2.f + k * 64.f, H, dim, 200, 255, false);
    if (!gridFloor) gridFloor = (uint16_t *)heap_caps_malloc(W * (H - HORIZON) * 2, MALLOC_CAP_SPIRAM);
    if (gridFloor) memcpy(gridFloor, fb + HORIZON * W, W * (H - HORIZON) * 2);
    memset(gridRows, 0, sizeof gridRows);
  }
  // Wipe last frame's horizontal lines by restoring their rows.
  uint8_t *prevRows = gridRows[cur ^ 1], *rows = gridRows[cur];
  memset(rows, 0, sizeof gridRows[0]);
  for (int y = HORIZON + 2; y < H; y++)
    if (prevRows[(y - HORIZON) >> 3] & (1 << ((y - HORIZON) & 7))) {
      if (gridFloor) memcpy(fb + y * W, gridFloor + (y - HORIZON) * W, W * 2);
      else rd::fillRect(0, y, W, 1, BLACK);
      rd::touch(0, y, W, 1);
    }
  // Horizontal lines: evenly spaced in depth, so they bunch up at the top.
  for (int k = 0; k < 10; k++) {
    const float z = (k + 1.f - gridPhase) / 10.f; // 0 (near) .. 1 (far)
    const float y = HORIZON + 2 + (H - HORIZON - 2) * (1.f - z) * (1.f - z);
    if (y < HORIZON + 3 || y >= H - 1) continue;
    const uint8_t op = (uint8_t)(60 + 195 * (1.f - z));
    wuLine(0, y, W - 1, y, dim, op, op, false);
    for (int r = (int)y; r <= (int)y + 1; r++) rows[(r - HORIZON) >> 3] |= 1 << ((r - HORIZON) & 7);
  }
  cur ^= 1;
}

} // namespace

void saverRenderFrame(uint32_t t) {
  switch (style) {
    case SAVER_MATRIX: frameMatrix(t); break;
    case SAVER_STARS: frameStars(t); break;
    case SAVER_RADAR: frameRadar(t); break;
    case SAVER_HYPER: frameHyper(t); break;
    case SAVER_DRIFT: frameDrift(t); break;
    case SAVER_BOUNCE: frameBounce(t); break;
    case SAVER_GRID: frameGrid(t); break;
    default: frameSkull(t); break;
  }
  fresh = false;
}

void saverStart(bool preview) {
  if (settings.saver == SAVER_OFF && !preview) return;
  saverStartStyle(settings.saver == SAVER_OFF ? SAVER_SKULL : settings.saver);
}

void saverStartStyle(uint8_t st) {
  style = st > SAVER_OFF && st < SAVER_COUNT ? st : SAVER_SKULL;
  if (style == SAVER_RADAR && !radarAlloc()) style = SAVER_SKULL; // no PSRAM left
  active = true;
  fresh = true;
  startMs = millis();
  nextFrame = 0;
  lastT = 0;
  rng = 0x5B3A11u;
  resetBoxes();
  nSegs[0] = nSegs[1] = 0;
  matrixReset();
  for (Star &s : stars) starReset(s, true);
  for (Star &s : hstars) starReset(s, true);
  for (Px &p : pxs) driftReset(p, true);
  for (Blip &b : blips) {
    b.a = rndf() * TWO_PI_F;
    b.r = 25.f + rndf() * 105.f;
    b.lit = 0x80000000u;
  }
  bx = rndf() * (W - LOGO_MID.w);
  by = rndf() * (H - LOGO_MID.h);
  bvx = 70.f;
  bvy = 52.f;
  bounceColor = 0;
  bLastX = -1000;
  gridPhase = 0;
  hyperV = hyperTarget = 0.05f;
  hyperNextChange = 0;
  Serial.printf("saver: start (%s)\n", SAVER_NAMES[style]);
}

void saverStop() {
  if (!active) return;
  active = false;
  Serial.println("saver: stop");
}

bool saverActive() { return active; }
uint32_t saverStartedAt() { return startMs; }

void saverTick() {
  if (!active) return;
  const uint32_t now = millis();
  if ((int32_t)(now - nextFrame) < 0) return;
  nextFrame = now + FRAME_MS;
  // FPS meter (serial): frames, render and flush time over ~2 s.
  static uint32_t statFrames = 0, statRender = 0, statFlush = 0, statStart = 0;
  const uint32_t t0 = micros();
  saverRenderFrame(now - startMs);
  const int remaining = sleepRemainingSeconds();
  if (remaining > 0 && remaining <= 5) {
    char label[24];
    snprintf(label, sizeof label, "Sleep in %ds", remaining);
    rd::fillRoundRect(W / 2 - 60, H - 42, 120, 30, 10, SKULL_BG);
    rd::textCentered(FONT_SMALL, W / 2, H - 27 - rd::lineHeight(FONT_SMALL) / 2, label, WHITE);
  }
  const uint32_t t1 = micros();
  rd::flush();
  const uint32_t t2 = micros();
  statFrames++;
  statRender += t1 - t0;
  statFlush += t2 - t1;
  if (now - statStart >= 2000) {
    if (statStart && statFrames)
      Serial.printf("saver: %s %.1f fps (render %lu us, flush %lu us)\n", SAVER_NAMES[style],
                    statFrames * 1000.f / (now - statStart), (unsigned long)(statRender / statFrames),
                    (unsigned long)(statFlush / statFrames));
    statStart = now;
    statFrames = statRender = statFlush = 0;
  }
}
