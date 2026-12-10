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
// LOGO_Y centres the whole composition: outer bar top ~26 px from the top
// edge, progress bar ~26 px from the bottom.
constexpr int LOGO_X = (rd::W - 180) / 2;
constexpr int LOGO_Y = 71;
constexpr int TITLE_Y = LOGO_Y + 218;
constexpr int LINES_Y = LOGO_Y + 280;
constexpr int LINE_PITCH = 18;
constexpr int PROGRESS_Y = LOGO_Y + 380;
constexpr int BLOCK_CHARS = 30; // width of the init-line block, in mono chars

// ---- Timeline (ms) ----
constexpr float T_APPEAR = 200;                 // fade in (once)
constexpr float T_CRACK0 = 200, T_CRACK1 = 420; // crack grows top -> bottom (once)
// Within each bar cycle: bar k lights at k*BAR_STEP over BAR_ON ms; all go
// dark together from BAR_OFF0 to BAR_OFF1.
constexpr float BAR_STEP = 110, BAR_ON = 90, BAR_OFF0 = 560, BAR_OFF1 = 720;
static_assert(BAR_OFF1 <= SPLASH_CYCLE_MS, "bars must be dark before the next cycle");
static_assert(2 * BAR_STEP + BAR_ON <= SPLASH_FINAL_MS, "final light-up must finish");

// ---- Signal bars: 3 fixed concentric arcs per side, above the head ----
constexpr int BARS = 3;
constexpr float BAR_ANGLE = 48.f * (float)M_PI / 180.f;     // from horizontal
constexpr float BAR_HALF_SPAN = 19.f * (float)M_PI / 180.f;
constexpr float BAR_THICK = 6.5f;
constexpr float BAR_R0 = 14.f;   // inner bar: head radius + this
constexpr float BAR_PITCH = 20.f; // radius step -> 13.5 px clear gap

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

void drawBars(float level[BARS], uint16_t col) {
  const float cx = LOGO_X + LOGO_HEAD_CX, cy = LOGO_Y + LOGO_HEAD_CY;
  const float right = -BAR_ANGLE, left = -(float)M_PI + BAR_ANGLE;
  for (int k = 0; k < BARS; k++) {
    if (level[k] <= 0.f) continue;
    const float r = LOGO_HEAD_R + BAR_R0 + k * BAR_PITCH;
    const uint8_t op = (uint8_t)(level[k] * 255.f);
    rd::arc(cx, cy, r, BAR_THICK, right - BAR_HALF_SPAN, right + BAR_HALF_SPAN, col, op);
    rd::arc(cx, cy, r, BAR_THICK, left - BAR_HALF_SPAN, left + BAR_HALF_SPAN, col, op);
  }
}

// Bar brightness at time u inside one cycle; `stayOn` for the final cycle.
void barLevels(float u, bool stayOn, float level[BARS]) {
  const float off = stayOn ? 1.f : 1.f - easeIn(clamp01((u - BAR_OFF0) / (BAR_OFF1 - BAR_OFF0)));
  for (int k = 0; k < BARS; k++)
    level[k] = easeOut(clamp01((u - k * BAR_STEP) / BAR_ON)) * off;
}

int monoAdvance() { return FONT_MONO.glyphs['M' - 32].advance; }

void drawBootText() {
  rd::textCentered(FONT_BRAND, rd::W / 2, TITLE_Y, "PROJECT SKULL BREAKER", TEXT, 2);
  rd::textCentered(FONT_BRAND, rd::W / 2, TITLE_Y + 26, "V3", accent565(), 2);
}

void drawBootLine(int i) {
  const int cw = monoAdvance();
  const int x = (rd::W - BLOCK_CHARS * cw) / 2, y = LINES_Y + i * LINE_PITCH;
  const BootLine &L = lines[i];
  rd::text(FONT_MONO, x, y, L.ok ? "[ OK ]" : "[FAIL]", L.ok ? accent565() : BAD);
  rd::text(FONT_MONO, x + 7 * cw, y, L.label, TEXT);
  rd::text(FONT_MONO, x + 16 * cw, y, L.value, TEXT2);
}

void drawProgress() {
  const int w = BLOCK_CHARS * monoAdvance(), x = (rd::W - w) / 2, y = PROGRESS_Y;
  rd::fillRoundRect(x, y, w, 3, 1, TRACK);
  if (lineCount) rd::fillRoundRect(x, y, w * lineCount / BOOT_STEPS, 3, 1, accent565());
}

} // namespace

void splashRender(uint32_t tms) {
  const float t = (float)tms;
  const float alpha = easeOut(clamp01(t / T_APPEAR));
  const float crack = easeOut(clamp01((t - T_CRACK0) / (T_CRACK1 - T_CRACK0)));
  float level[BARS] = {0, 0, 0};
  if (t >= SPLASH_INTRO_MS) {
    const float u = t - SPLASH_INTRO_MS;
    const int cycle = (int)(u / SPLASH_CYCLE_MS);
    barLevels(u - cycle * SPLASH_CYCLE_MS, cycle >= SPLASH_CYCLES, level);
  }
  rd::clear(BG);
  drawSkull(alpha, crack, accent565());
  drawBars(level, accent565());
}

void splashPlay() {
  const uint32_t t0 = millis();
  int frames = 0;
  for (;;) {
    uint32_t t = millis() - t0;
    if (t > SPLASH_TOTAL_MS) t = SPLASH_TOTAL_MS;
    splashRender(t);
    rd::flush();
    frames++;
    if (t >= SPLASH_TOTAL_MS) break;
  }
  const uint32_t dt = millis() - t0;
  Serial.printf("splash: %d frames in %lu ms (%.1f fps)\n", frames, (unsigned long)dt,
                frames * 1000.f / dt);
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
  splashRender(SPLASH_TOTAL_MS);
  drawBootText();
  for (int i = 0; i < lineCount; i++) drawBootLine(i);
  drawProgress();
}
