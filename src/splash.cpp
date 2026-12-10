// Project Skull Breaker v3 — boot splash + boot screen. See include/splash.h.

#include "splash.h"
#include <Arduino.h>
#include <math.h>
#include "gen/assets.h"
#include "render.h"
#include "settings.h"

namespace {
using rd::hex;

constexpr uint16_t BG = hex(0x0A0B0D);
constexpr uint16_t TEXT = hex(0xE8EAED);
constexpr uint16_t TEXT2 = hex(0x8B919A);
constexpr uint16_t TRACK = hex(0x1F2228);
constexpr uint16_t BAD = hex(0xFF4D5E);

// Skull position: fixed for splash AND boot screen (it never moves).
constexpr int LOGO_X = (rd::W - 180) / 2;
constexpr int LOGO_Y = 86;

// ---- Timeline (ms) ----
constexpr float T_APPEAR = 200;               // fade in
constexpr float T_CRACK0 = 200, T_CRACK1 = 420; // crack grows top -> bottom
constexpr float T_WAVE0 = 380, WAVE_GAP = 130, WAVE_LIFE = 400;
constexpr int WAVES = 3;
// The last pulse must be gone by the hold point, or it freezes on the boot screen.
static_assert(T_WAVE0 + (WAVES - 1) * WAVE_GAP + WAVE_LIFE <= SPLASH_HOLD_MS, "waves overrun hold");
constexpr float T_FADE0 = SPLASH_HOLD_MS;      // fade out to empty
constexpr float T_END = SPLASH_LOOP_MS;

// ---- Waves: two arcs per pulse, mirrored, above the head ----
constexpr float WAVE_ANGLE = 48.f * (float)M_PI / 180.f;     // from horizontal
constexpr float WAVE_HALF_SPAN = 19.f * (float)M_PI / 180.f; // at full size
constexpr float WAVE_THICK = 6.5f;
constexpr float WAVE_GROW = 58.f; // px travelled outward

constexpr int BOOT_STEPS = 5;
struct BootLine {
  char label[12];
  char value[26];
  bool ok;
};
BootLine lines[BOOT_STEPS];
int lineCount = 0;

float clamp01(float v) { return v < 0.f ? 0.f : (v > 1.f ? 1.f : v); }
float easeOut(float t) { t = 1.f - t; return 1.f - t * t * t; }
float easeIn(float t) { return t * t * t; }

void drawSkull(float alpha, float crack, uint16_t col) {
  const AlphaMask &nc = LOGO_NOCRACK, &cr = LOGO_CRACK;
  const int a8 = (int)(alpha * 256.f);
  if (a8 <= 0) return;
  // Rows above yT show the crack; 1 px soft leading edge.
  const float yT = LOGO_CRACK_TOP + crack * (LOGO_CRACK_BOTTOM - LOGO_CRACK_TOP + 1);
  uint16_t *fb = rd::buffer();
  rd::touch(LOGO_X, LOGO_Y, nc.w, nc.h);
  for (int y = 0; y < nc.h; y++) {
    const int reveal = (int)(clamp01(yT - y) * 256.f);
    const uint8_t *n = nc.data + y * nc.w;
    const uint8_t *c = cr.data + y * nc.w;
    uint16_t *dst = fb + (LOGO_Y + y) * rd::W + LOGO_X;
    for (int x = 0; x < nc.w; x++) {
      int v = n[x] - ((c[x] * reveal) >> 8);
      if (v <= 0) continue;
      v = (v * a8) >> 8;
      dst[x] = rd::blend(col, dst[x], (uint8_t)(v > 255 ? 255 : v));
    }
  }
}

void drawWaves(float t, float alpha, uint16_t col) {
  const float cx = LOGO_X + LOGO_HEAD_CX, cy = LOGO_Y + LOGO_HEAD_CY;
  const float r0 = LOGO_HEAD_R + 12.f;
  for (int k = 0; k < WAVES; k++) {
    const float u = (t - (T_WAVE0 + k * WAVE_GAP)) / WAVE_LIFE;
    if (u <= 0.f || u >= 1.f) continue;
    const float r = r0 + WAVE_GROW * easeOut(u);
    // Span opens, holds, then closes back to its centre (no fading).
    float env = u < 0.3f ? u / 0.3f : (u > 0.7f ? (1.f - u) / 0.3f : 1.f);
    env = easeOut(clamp01(env));
    const float half = WAVE_HALF_SPAN * env;
    if (half * r < 0.75f) continue;
    const uint8_t op = (uint8_t)(alpha * 255.f);
    const float right = -WAVE_ANGLE, left = -(float)M_PI + WAVE_ANGLE;
    rd::arc(cx, cy, r, WAVE_THICK, right - half, right + half, col, op);
    rd::arc(cx, cy, r, WAVE_THICK, left - half, left + half, col, op);
  }
}

int monoAdvance() { return FONT_MONO.glyphs['M' - 32].advance; }

void drawBootText() {
  rd::textCentered(FONT_BRAND, rd::W / 2, 304, "PROJECT SKULL BREAKER", TEXT, 2);
  rd::textCentered(FONT_BRAND, rd::W / 2, 330, "V3", accent565(), 2);
}

void drawBootLine(int i) {
  const int cw = monoAdvance();
  const int x = 24, y = 366 + i * 18;
  const BootLine &L = lines[i];
  rd::text(FONT_MONO, x, y, L.ok ? "[ OK ]" : "[FAIL]", L.ok ? accent565() : BAD);
  rd::text(FONT_MONO, x + 7 * cw, y, L.label, TEXT);
  rd::text(FONT_MONO, x + 16 * cw, y, L.value, TEXT2);
}

void drawProgress() {
  const int x = 24, w = rd::W - 48, y = 466;
  rd::fillRoundRect(x, y, w, 3, 1, TRACK);
  if (lineCount) rd::fillRoundRect(x, y, w * lineCount / BOOT_STEPS, 3, 1, accent565());
}

} // namespace

void splashRender(uint32_t tms, bool finalPass) {
  const float t = (float)tms;
  float alpha = easeOut(clamp01(t / T_APPEAR));
  if (!finalPass && t > T_FADE0) alpha *= 1.f - easeIn(clamp01((t - T_FADE0) / (T_END - T_FADE0)));
  const float crack = easeOut(clamp01((t - T_CRACK0) / (T_CRACK1 - T_CRACK0)));
  rd::clear(BG);
  drawSkull(alpha, crack, accent565());
  drawWaves(t, alpha, accent565());
}

void splashPlay(int loops) {
  for (int l = 0; l <= loops; l++) {
    const bool finalPass = (l == loops);
    const uint32_t end = finalPass ? SPLASH_HOLD_MS : SPLASH_LOOP_MS;
    const uint32_t t0 = millis();
    int frames = 0;
    for (;;) {
      uint32_t t = millis() - t0;
      if (t > end) t = end;
      splashRender(t, finalPass);
      rd::flush();
      frames++;
      if (t >= end) break;
    }
    Serial.printf("splash pass %d: %d frames in %lu ms (%.1f fps)\n", l, frames,
                  (unsigned long)(millis() - t0), frames * 1000.f / (millis() - t0));
  }
}

void bootScreenBegin() {
  lineCount = 0;
  drawBootText();
  drawProgress();
  rd::flush();
}

void bootLine(const char *label, const char *value, bool ok) {
  if (lineCount >= BOOT_STEPS) return;
  BootLine &L = lines[lineCount];
  snprintf(L.label, sizeof L.label, "%s", label);
  snprintf(L.value, sizeof L.value, "%s", value);
  L.ok = ok;
  drawBootLine(lineCount);
  lineCount++;
  drawProgress();
  rd::flush();
}

void bootRenderAll() {
  splashRender(SPLASH_HOLD_MS, true);
  drawBootText();
  for (int i = 0; i < lineCount; i++) drawBootLine(i);
  drawProgress();
}
