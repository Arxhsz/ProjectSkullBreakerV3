// Project Skull Breaker v3 — boot splash + boot screen. See include/splash.h.

#include "splash.h"
#include <Arduino.h>
#include <math.h>
#include "gen/assets.h"
#include "render.h"
#include "settings.h"
#include <string.h>

namespace {
using rd::hex;

constexpr uint16_t BG = hex(0x0A0B0D);
constexpr uint16_t TEXT = hex(0xE8EAED);
constexpr uint16_t TEXT2 = hex(0x8B919A);
constexpr uint16_t TRACK = hex(0x1F2228);
constexpr uint16_t BAD = hex(0xFF4D5E);

// Skull position: fixed for splash AND boot screen (it never moves).
// LOGO_Y centres the whole composition: outer bar top ~23 px from the top
// edge, progress bar ~23 px from the bottom.
constexpr int LOGO_X = (rd::W - 180) / 2;
constexpr int LOGO_Y_BASE = 71;
constexpr int TITLE_Y = LOGO_Y_BASE + 208;    // 8 px under the skull
constexpr int WORDMARK_Y = LOGO_Y_BASE + 234; // V3 sits right under the title
constexpr int LINES_Y = LOGO_Y_BASE + 286;    // 12 px under the V3
constexpr int LINE_PITCH = 17;
constexpr int LOG_ROWS = 5;     // visible log lines (older ones scroll away)
constexpr int PROGRESS_Y = LOGO_Y_BASE + 379;
constexpr int BLOCK_CHARS = 32; // width of the log block, in mono chars
constexpr uint16_t WARN = hex(0xFFB020);

// ---- Timeline (ms) ----
constexpr float T_APPEAR = 260;                 // fade in (once)
constexpr float T_CRACK0 = 280, T_CRACK1 = 580; // crack grows top -> bottom (once)
// Within each bar cycle: bar k lights at k*BAR_STEP over BAR_ON ms; all go
// dark together from BAR_OFF0 to BAR_OFF1.
constexpr float BAR_STEP = 145, BAR_ON = 115, BAR_OFF0 = 740, BAR_OFF1 = 950;
static_assert(BAR_OFF1 <= SPLASH_CYCLE_MS, "bars must be dark before the next cycle");
static_assert(2 * BAR_STEP + BAR_ON <= SPLASH_FINAL_MS, "final light-up must finish");

// ---- Signal bars: 3 fixed concentric arcs per side, above the head ----
constexpr int BARS = 3;
constexpr float BAR_ANGLE = 48.f * (float)M_PI / 180.f;     // from horizontal
constexpr float BAR_HALF_SPAN = 19.f * (float)M_PI / 180.f;
constexpr float BAR_THICK = 6.5f;
constexpr float BAR_R0 = 14.f;   // inner bar: head radius + this
constexpr float BAR_PITCH = 20.f; // radius step -> 13.5 px clear gap

constexpr int MAX_LINES = 24;
struct BootLine {
  char label[14];
  char value[24];
  BootState state;
};
BootLine lines[MAX_LINES];
int lineCount = 0, stepsTotal = 1, stepsDone = 0, failures = 0, notConnected = 0;
uint32_t stepStart = 0;
bool finished = false;
char summary[40] = "";

int logoDy = 0; // vertical offset for drawSkull/drawBars (screen saver)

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
  const int LOGO_Y = LOGO_Y_BASE + logoDy;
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
  const int LOGO_Y = LOGO_Y_BASE + logoDy;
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
int blockX() { return (rd::W - BLOCK_CHARS * monoAdvance()) / 2; }

void drawBootText() {
  rd::textCentered(FONT_BRAND, rd::W / 2, TITLE_Y, "PROJECT SKULL BREAKER", TEXT, 2);
  rd::mask(WORDMARK_V3, (rd::W - WORDMARK_V3.w) / 2, WORDMARK_Y, accent565());
}

// "[    ]" with a sliding bar while running.
void tagText(const BootLine &L, uint32_t now, char *out, uint16_t &col) {
  switch (L.state) {
    case BootState::Ok: strcpy(out, "[ OK ]"); col = accent565(); return;
    case BootState::Fail: strcpy(out, "[FAIL]"); col = BAD; return;
    case BootState::NotConnected: strcpy(out, "[ NC ]"); col = WARN; return;
    case BootState::Running: break;
  }
  strcpy(out, "[    ]");
  int k = (now / 90) % 6;
  out[1 + (k < 4 ? k : 6 - k)] = '=';
  col = TEXT2;
}

void drawLog(uint32_t now) {
  const int cw = monoAdvance(), x = blockX();
  rd::fillRect(0, LINES_Y, rd::W, LOG_ROWS * LINE_PITCH, BG); // full width: nothing lingers
  const int total = lineCount + (finished ? 1 : 0);
  const int first = total > LOG_ROWS ? total - LOG_ROWS : 0;
  for (int i = first; i < total; i++) {
    const int y = LINES_Y + (i - first) * LINE_PITCH;
    if (i == lineCount) { // summary line
      rd::text(FONT_MONO, x, y, summary, failures ? BAD : accent565());
      continue;
    }
    const BootLine &L = lines[i];
    char tag[8];
    uint16_t tc;
    tagText(L, now, tag, tc);
    rd::text(FONT_MONO, x, y, tag, tc);
    rd::text(FONT_MONO, x + 7 * cw, y, L.label, TEXT);
    char val[BLOCK_CHARS - 19 + 1];
    snprintf(val, sizeof val, "%s", L.value); // clip to the log column
    rd::text(FONT_MONO, x + 19 * cw, y, val,
             L.state == BootState::Fail ? BAD : (L.state == BootState::Running ? TEXT2 : TEXT2));
  }
}

void drawProgress() {
  const int w = BLOCK_CHARS * monoAdvance(), x = blockX(), y = PROGRESS_Y;
  rd::fillRoundRect(x, y, w, 3, 1, TRACK);
  int done = stepsDone > stepsTotal ? stepsTotal : stepsDone;
  if (done) rd::fillRoundRect(x, y, w * done / stepsTotal, 3, 1, accent565());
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

void splashSaverRender(uint32_t tms, int dy, uint16_t col) {
  // Skull held, signal bars cycling forever. Centred on the screen + dy.
  logoDy = (rd::H - LOGO_NOCRACK.h) / 2 - LOGO_Y_BASE + dy;
  float level[BARS];
  const uint32_t cyc = (uint32_t)SPLASH_CYCLE_MS + 500; // a slower, calmer loop
  barLevels((float)(tms % cyc), false, level);
  rd::clear(BG);
  drawSkull(1.f, 1.f, col);
  drawBars(level, col);
  logoDy = 0;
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

void bootScreenBegin(int totalSteps, bool fromSplash) {
  lineCount = stepsDone = failures = notConnected = 0;
  stepsTotal = totalSteps > 0 ? totalSteps : 1;
  finished = false;
  if (!fromSplash) splashRender(SPLASH_TOTAL_MS); // splash skipped: show the held skull
  drawBootText();
  drawProgress();
  rd::flush();
}

void bootStep(const char *label, const char *working) {
  if (lineCount >= MAX_LINES) lineCount = MAX_LINES - 1;
  BootLine &L = lines[lineCount++];
  snprintf(L.label, sizeof L.label, "%s", label);
  snprintf(L.value, sizeof L.value, "%s", working);
  L.state = BootState::Running;
  stepStart = millis();
  drawLog(stepStart);
  rd::flush();
  Serial.printf("boot: %s ...\n", label);
}

void bootStepDone(BootState s, const char *value, uint32_t minMs) {
  if (!lineCount) return;
  BootLine &L = lines[lineCount - 1];
  while (millis() - stepStart < minMs) { // keep the spinner moving
    drawLog(millis());
    rd::flush();
    delay(15);
  }
  snprintf(L.value, sizeof L.value, "%s", value);
  L.state = s;
  if (s == BootState::Fail) failures++;
  if (s == BootState::NotConnected) notConnected++;
  stepsDone++;
  drawLog(millis());
  drawProgress();
  rd::flush();
  static const char *names[] = {"..", "OK", "FAIL", "NC"};
  Serial.printf("boot: [%s] %s %s\n", names[(int)s], L.label, value);
}

int bootFinish() {
  finished = true;
  stepsDone = stepsTotal;
  if (failures) snprintf(summary, sizeof summary, "%d FAILED - continuing", failures);
  else if (notConnected) snprintf(summary, sizeof summary, "READY  (%d not connected)", notConnected);
  else snprintf(summary, sizeof summary, "READY  all systems go");
  drawLog(millis());
  drawProgress();
  rd::flush();
  Serial.printf("boot: %s\n", summary);
  return failures;
}

void bootRenderAll() {
  splashRender(SPLASH_TOTAL_MS);
  drawBootText();
  drawLog(millis());
  drawProgress();
}
