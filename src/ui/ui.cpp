// Project Skull Breaker v3 — menu UI. See include/ui.h.
//
// Every change marks the UI dirty; uiTick() redraws the whole screen into
// the PSRAM framebuffer and rd::flush() sends only the pixels that changed.
//
// Modern List and Modern Compact share the same theme and screen model.

#include "ui.h"
#include "apps.h"
#include "fuel_gauge.h"
#include <Arduino.h>
#include <string.h>
#include "render.h"
#include "settings.h"
#include "storage.h"
#include "ui_kit.h"
#include "radio_checks.h"
#include <esp_heap_caps.h>

// Logs free internal + PSRAM heap around every app open/close so a crash from
// "too many apps" shows which app leaks and whether internal RAM is the floor.
static void logHeap(const char *tag);
// Below this much free internal RAM, refuse to open another app and say so,
// rather than letting the next allocation hard-fault.
static constexpr size_t MIN_APP_INTERNAL = 24000;

namespace {
using rd::hex;
using rd::W;
using kit::Pal;
using kit::Row;
using kit::Trail;
using kit::TR_NONE;
using kit::TR_CHEVRON;
using kit::TR_CHECK;

// ------------------------------------------------------------- palettes
// Modern: near-black or soft white base; accent on top.
constexpr Pal MODERN_DARK = {hex(0x0A0B0D), hex(0x15171B), hex(0x1F2228), hex(0x272B32), hex(0x272B32),
                             hex(0xE8EAED), hex(0xE8EAED), hex(0x8B919A), hex(0x545A63), hex(0x0A0B0D)};
constexpr Pal MODERN_LIGHT = {hex(0xF1F2F4), hex(0xFFFFFF), hex(0xE3E5E9), hex(0xD9DCE1), hex(0xD9DCE1),
                              hex(0x111317), hex(0x111317), hex(0x5B626C), hex(0x9AA1AB), hex(0xF1F2F4)};
bool compact() { return settings.layout == LAYOUT_MODERN_COMPACT; }
const Pal &P() {
  bool light = settings.mode == MODE_LIGHT;
  return light ? MODERN_LIGHT : MODERN_DARK;
}
uint16_t A() { return accent565(); }
uint16_t INK() { return accentInk(); }

enum IconSize { I20 = 0, I24 = 1, I40 = 2, I72 = 3 };

// ------------------------------------------------------------- geometry
// Modern
constexpr int M_LIST_Y = 104, M_ROW_H = 50, M_ROW_PITCH = 56, M_VISIBLE = 6;
constexpr int COMPACT_ROW_H = 34, COMPACT_ROW_PITCH = 37, COMPACT_VISIBLE = 9;
constexpr int M_X = 12, M_W = W - 24;

constexpr int MAX_DEPTH = 6;

// ---------------------------------------------------------------- state
struct Level {
  const Menu *menu;
  int sel, top;
};
Level stack[MAX_DEPTH];
int depth = 0;

enum class Screen : uint8_t { Menu, Placeholder, Option, Slider, Confirm, About, Storage, App };
Screen screen = Screen::Menu;
const MenuItem *openItem = nullptr;
const AppSpec *app = nullptr; // open feature app (Screen::App)
int pickSel = 0, pickTop = 0;
bool dirty = true;
int framesToTime = 4;
struct ListMove {
  int previous, next, top;
  void (*rowAt)(int, kit::Row &);
} listMove{};

void invalidate() {
  listMove.rowAt = nullptr;
  dirty = true;
}

// Short hardware events share the empty center of the status bar.
char systemMsg[32] = "";
uint32_t systemStart = 0;
constexpr uint32_t SYSTEM_MS = 2200, FADE_MS = 260;
uint8_t noticeAlpha, chargeAlpha;
uint32_t barFrame;

uint8_t easeAlpha(uint32_t elapsed) {
  if (elapsed >= FADE_MS) return 255;
  const float t = float(elapsed) / FADE_MS;
  return uint8_t(255.f * t * t * (3.f - 2.f * t) + 0.5f);
}

// Track only opacity. No status item changes position during a transition.
bool updateBar(uint32_t now) {
  // The bolt describes charger input, including when charge has terminated.
  const bool charging = chargerInputPresent();
  static bool target = charging;
  static uint8_t from = charging ? 255 : 0;
  static uint32_t changedAt = now;
  if (charging != target) {
    from = chargeAlpha;
    target = charging;
    changedAt = now;
  }
  if (now - barFrame < 16) return false;
  barFrame = now;
  const int end = target ? 255 : 0;
  const uint8_t charge = from + (end - from) * easeAlpha(now - changedAt) / 255;
  const uint32_t age = now - systemStart;
  if (age >= SYSTEM_MS) systemMsg[0] = 0;
  const uint8_t notice = systemMsg[0] ? easeAlpha(min(age, SYSTEM_MS - age)) : 0;
  if (charge == chargeAlpha && notice == noticeAlpha) return false;
  chargeAlpha = charge;
  noticeAlpha = notice;
  return true;
}

char toastMsg[48] = "";
uint32_t toastStart = 0;
bool toastErr = false;
const AlphaMask *toastIcon = nullptr;
constexpr uint32_t T_TOAST = 2600;

// Hover animation
const IconAnim *hoverAnim = nullptr;
uint32_t animStart = 0;
uint32_t nextAnimAt = 0;

// ---------------------------------------------------------------- fonts
const AAFont &fSmall() { return FONT_SMALL; }

int visibleRows() { return compact() ? COMPACT_VISIBLE : M_VISIBLE; }
int rowHeight() { return compact() ? COMPACT_ROW_H : M_ROW_H; }
int rowY(int k) {
  return M_LIST_Y + k * (compact() ? COMPACT_ROW_PITCH : M_ROW_PITCH);
}

void keepVisible(int sel, int &top, int count) {
  int vis = visibleRows();
  if (sel < top) top = sel;
  if (sel >= top + vis) top = sel - vis + 1;
  if (top > count - vis) top = count - vis;
  if (top < 0) top = 0;
}

// Copy `s` into buf, shortened with "..." to fit maxW pixels.
const char *fit(const AAFont &f, const char *s, int maxW, char *buf, int n) {
  snprintf(buf, n, "%s", s);
  if (rd::textWidth(f, buf) <= maxW) return buf;
  int len = strlen(buf);
  while (len > 1) {
    buf[--len] = 0;
    char tmp[96];
    snprintf(tmp, sizeof tmp, "%s...", buf);
    if (rd::textWidth(f, tmp) <= maxW) {
      snprintf(buf, n, "%s", tmp);
      return buf;
    }
  }
  return buf;
}

// -------------------------------------------------------------- row model

char *valueBuf() {
  static char bufs[12][24];
  static int slot = 0;
  return bufs[slot++ % 12];
}

int pct(int v) { return (v * 100 + 127) / 255; }

Row rowForItem(const MenuItem &it) {
  Row r;
  r.icon = it.icon;
  r.label = it.label;
  r.sub = it.subtitle;
  r.trail = TR_CHEVRON;
  switch (it.kind) {
    case ItemKind::Option: {
      const OptionSpec *o = (const OptionSpec *)it.ref;
      int cur = o->get();
      r.value = o->name(cur);
      if (o->swatch) r.valueSwatch = o->swatch(cur);
      break;
    }
    case ItemKind::Slider: {
      const SliderSpec *s = (const SliderSpec *)it.ref;
      char *b = valueBuf();
      snprintf(b, 24, "%d%%", pct(s->get()));
      r.value = b;
      break;
    }
    case ItemKind::Toggle:
      r.toggle = ((const ToggleSpec *)it.ref)->get() ? 1 : 0;
      r.trail = TR_NONE;
      break;
    case ItemKind::Action:
      r.trail = ((const ActionSpec *)it.ref)->confirm ? TR_CHEVRON : TR_NONE;
      break;
    default:
      break;
  }
  return r;
}

void swatch(float cx, float cy, float r, uint32_t rgb, uint16_t ringBg) {
  rd::fillCircle(cx, cy, r + 2, ringBg);
  rd::fillCircle(cx, cy, r, hex(rgb));
}

// --------------------------------------------------------- chrome: status
uint16_t batteryColor(const FuelReading &gauge, uint16_t gray, bool light, bool charging) {
  if (charging) return light ? hex(0x007A41) : hex(0x45EF91);
  if (gauge.state != GaugeState::Ready) return gray;

  const uint16_t yellow = light ? hex(0x906C00) : hex(0xFFDC42);
  const uint16_t orange = light ? hex(0xBD5000) : hex(0xFF902E);
  const uint16_t red = light ? hex(0xC51D32) : hex(0xFF4050);
  const int pct = gauge.percent;
  if (pct >= 80) return gray;
  if (pct >= 45) return rd::blend(gray, yellow, (pct - 45) * 255 / 35);
  if (pct >= 25) return rd::blend(yellow, orange, (pct - 25) * 255 / 20);
  if (pct > 10) return rd::blend(orange, red, (pct - 10) * 255 / 15);
  return red;
}

void battery(int rightX, int cy, uint16_t gray, const AAFont &f) {
  const auto &gauge = fuelGaugeReading();
  const bool light = settings.mode == MODE_LIGHT;
  const uint16_t green = batteryColor(gauge, gray, light, true);
  const uint16_t c = rd::blend(green, batteryColor(gauge, gray, light, false), chargeAlpha);
  constexpr int bw = 22, bh = 11;
  const int bx = rightX - bw - 2, by = cy - bh / 2;
  rd::strokeRoundRect(bx, by, bw, bh, 2, 1, c);
  rd::fillRoundRect(bx + bw, cy - 2, 2, 4, 1, c);
  char label[6] = "--%";
  if (gauge.state == GaugeState::Ready) {
    snprintf(label, sizeof label, "%u%%", static_cast<unsigned>(gauge.percent));
    const int fill = ((bw - 4) * gauge.percent + 50) / 100;
    if (fill) rd::fillRect(bx + 2, by + 2, fill, bh - 4, c);
  }
  if (chargeAlpha) {
    // Anti-aliased 10 x 14 bolt before the percentage, leaving the outer margin fixed.
    static constexpr uint8_t pixels[] = {
      0,0,0,0,0,0,65,182,0,0,
      0,0,0,0,0,72,248,199,0,0,
      0,0,0,0,71,248,255,106,0,0,
      0,0,0,70,248,255,250,20,0,0,
      0,0,70,248,255,255,167,0,0,0,
      0,68,248,255,255,255,75,0,0,0,
      49,248,255,255,255,255,255,255,255,157,
      157,255,255,255,255,255,255,255,248,49,
      0,0,0,75,255,255,255,248,68,0,
      0,0,0,167,255,255,248,70,0,0,
      0,0,20,250,255,248,70,0,0,0,
      0,0,106,255,248,71,0,0,0,0,
      0,0,199,248,72,0,0,0,0,0,
      0,0,182,65,0,0,0,0,0,0
    };
    rd::mask({pixels, 10, 14}, bx - 6 - rd::textWidth(f, label) - 15, cy - 7, green, chargeAlpha);
  }
  // Digits carry no descender, so lineHeight-centering leaves them ~2 px high
  // of the battery body; nudge down to sit on the icon's vertical center.
  rd::textRight(f, bx - 6, cy - rd::lineHeight(f) / 2 + 2, label, c);
}

constexpr int BAR_H = 32; // Modern top bar height
void statusBar() {
  const Pal &p = P();
  const bool sd = storageInfo().mounted;
  const bool light = settings.mode == MODE_LIGHT;
  const bool removed = storageInfo().removed;
  const AlphaMask &sdIcon = removed ? SD_STATUS_REMOVED : SD_STATUS;
  const uint16_t sdCol = removed ? hex(0xFF4D5E) :
      (sd ? (light ? p.text : hex(0xFFFFFF)) : p.text3);
  // Modern: a defined bar (subtle fill + hairline) so it doesn't float.
  const int cy = BAR_H / 2 - 1;
  const uint16_t bar = rd::blend(p.surf, p.bg, 120);
  rd::fillRect(0, 0, W, BAR_H, bar);
  rd::fillRect(0, BAR_H - 1, W, 1, p.line);
  constexpr int logoX = 14;
  rd::mask(LOGO_SMALL, logoX, cy - LOGO_SMALL.h / 2, light ? INK() : A());
  rd::mask(sdIcon, logoX + LOGO_SMALL.w + 11, cy - sdIcon.h / 2, sdCol);
  battery(W - 14, cy, p.text2, FONT_SMALL);
  const int remaining = sleepRemainingSeconds();
  const char *fault = radioFaultText();
  const bool sleepSoon = remaining > 0 && remaining <= 5;
  if (systemMsg[0] || sleepSoon || fault) {
    // Reserve space for 100%, the battery and the charging bolt.
    const int left = logoX + LOGO_SMALL.w + 11 + sdIcon.w + 8;
    const int right = W - 14 - 24 - 15 - 6 - rd::textWidth(FONT_SMALL, "100%") - 8;
    char buf[32];
    char countdown[24];
    snprintf(countdown, sizeof countdown, "Sleep in %ds", remaining);
    // Priority: a transient system notice, then the sleep countdown, then the
    // persistent radio-fault note.
    const char *base = systemMsg[0] ? systemMsg : sleepSoon ? countdown : fault;
    const int room = 2 * min(W / 2 - left, right - W / 2);
    const char *text = fit(FONT_SMALL, base, room - 16, buf, sizeof buf);
    const int width = (rd::textWidth(FONT_SMALL, text) + 17) & ~1;
    const uint8_t alpha = systemMsg[0] ? noticeAlpha : 255;
    const uint16_t fill = rd::blend(p.surfSel, bar, alpha);
    const bool warn = !systemMsg[0] && !sleepSoon && fault;
    const uint16_t tcol = warn ? hex(0xFF657D) : p.text;
    rd::fillRoundRect((W - width) / 2, cy - 11, width, 22, 11, fill);
    rd::textCentered(FONT_SMALL, W / 2, cy - rd::lineHeight(FONT_SMALL) / 2,
                     text, rd::blend(tcol, fill, alpha));
  }
}

void header(const char *title, const char *sub) {
  const Pal &p = P();
  char titleBuf[48], subBuf[64];
  rd::text(FONT_TITLE, 16, 41, fit(FONT_TITLE, title, W - 32, titleBuf, sizeof titleBuf), p.text);
  if (sub) rd::text(FONT_SMALL, 16, 72, fit(FONT_SMALL, sub, W - 32, subBuf, sizeof subBuf), p.text2);
  rd::fillRect(M_X, 94, M_W, 1, p.line);
}

// Footer hints. turn/press may be nullptr; back = show the BOOT hint.
void footer(const char *turn, const char *press, bool back) {
  const Pal &p = P();
  rd::fillRect(M_X, 443, M_W, 1, p.line);
  const char *keys[3] = {turn ? "TURN" : nullptr, press ? "PRESS" : nullptr, back ? "BOOT" : nullptr};
  const char *labels[3] = {turn, press, "back"};
  int total = 0, n = 0;
  for (int i = 0; i < 3; i++) {
    if (!keys[i]) continue;
    total += rd::textWidth(FONT_SMALL, keys[i], 1) + 5 + rd::textWidth(FONT_SMALL, labels[i]);
    n++;
  }
  total += (n - 1) * 18;
  int x = (W - total) / 2;
  for (int i = 0; i < 3; i++) {
    if (!keys[i]) continue;
    x = rd::text(FONT_SMALL, x, 451, keys[i], INK(), 1) + 5;
    x = rd::text(FONT_SMALL, x, 451, labels[i], p.text3) + 18;
  }
}

// ------------------------------------------------------------- controls
void switchModern(int rightX, int cy, bool on) {
  const Pal &p = P();
  constexpr int w = 34, h = 18;
  const int x = rightX - w, y = cy - h / 2;
  rd::fillRoundRect(x, y, w, h, h / 2, on ? A() : p.border);
  rd::fillCircle(on ? x + w - h / 2.f : x + h / 2.f, cy, 6, on ? onAccent() : p.text3);
}

// ------------------------------------------------------------------ rows
// 4 rising signal bars in a h x h box.
void signalBarsAt(int x, int y, int h, int bars, uint16_t on, uint16_t off) {
  const int bw = (h - 3 * 2) / 4; // 4 bars, 2 px gaps
  for (int i = 0; i < 4; i++) {
    const int bh = h * (i + 1) / 4;
    rd::fillRoundRect(x + i * (bw + 2), y + h - bh, bw, bh, 1, i < bars ? on : off);
  }
}

const AlphaMask *iconFrame(const AlphaMask *icon, int sizeIdx, bool sel) {
  if (!sel || !hoverAnim || hoverAnim->icon != icon) return &icon[sizeIdx];
  int f = ((millis() - animStart) / hoverAnim->frameMs) % hoverAnim->frames;
  if (sizeIdx == I24) return &hoverAnim->f24[f];
  if (sizeIdx == I40) return &hoverAnim->f40[f];
  return &icon[sizeIdx];
}

void rowModern(int y, const Row &r, bool sel) {
  const Pal &p = P();
  const bool small = compact();
  const int h = rowHeight(), radius = small ? 5 : 8;
  const uint16_t fill = sel ? p.surfSel : p.surf;
  rd::fillRoundRect(M_X, y, M_W, h, radius, fill);
  if (sel) {
    rd::strokeRoundRect(M_X, y, M_W, h, radius, 1, INK());
    rd::fillRoundRect(M_X + 3, y + 8, 2, h - 16, 1, INK());
  } else if (settings.mode == MODE_LIGHT) {
    rd::strokeRoundRect(M_X, y, M_W, h, radius, 1, p.border);
  }

  int tx = M_X + 18;
  if (r.number) {
    char number[4];
    snprintf(number, sizeof number, "%02u", static_cast<unsigned>(r.number));
    rd::textCentered(FONT_MONO, M_X + 27, y + (h - rd::lineHeight(FONT_MONO)) / 2,
                     number, sel ? INK() : p.text2);
    tx = M_X + 47;
  } else if (r.icon || r.swatch >= 0 || r.bars >= 0) {
    const int tile = small ? 26 : 34;
    const int bx = M_X + 9, by = y + (h - tile) / 2;
    if (r.bars >= 0)
      signalBarsAt(bx + (tile - 18) / 2, by + (tile - 18) / 2, 18, r.bars, INK(), p.border);
    else if (r.icon) {
      const int inset = (tile - 24) / 2;
      rd::mask(*iconFrame(r.icon, I24, sel), bx + inset, by + inset, sel ? INK() : p.text2);
    } else swatch(bx + tile / 2, by + tile / 2, small ? 8 : 10, r.swatch, fill);
    tx = bx + tile + 8;
  }

  int right = M_X + M_W - 14;
  if (r.trail == TR_CHEVRON) {
    rd::mask(ICON_CHEVRON[I20], right - 14, y + (h - 20) / 2, sel ? INK() : p.text3);
    right -= 24;
  } else if (r.trail == TR_CHECK) {
    rd::mask(ICON_CHECK[I24], right - 22, y + (h - 24) / 2, INK());
    right -= 32;
  } else if (r.trail == kit::TR_BOX || r.trail == kit::TR_BOX_CHECK) {
    constexpr int box = 18;
    const int x = right - box;
    const int boxY = y + (h - box) / 2;
    if (r.trail == kit::TR_BOX_CHECK) {
      rd::fillRoundRect(x, boxY, box, box, 4, INK());
      rd::mask(ICON_CHECK[I20], x - 1, boxY - 1, fill);
    } else {
      rd::strokeRoundRect(x, boxY, box, box, 4, 1, p.text2);
    }
    right -= box + 10;
  }
  if (r.toggle >= 0) {
    switchModern(right, y + h / 2, r.toggle);
    right -= 50;
  }
  const char *sub = r.sub;
  int32_t subSwatch = -1;
  if (r.value && r.sub) { // two-line row: the current value replaces the subtitle
    sub = r.value;
    subSwatch = r.valueSwatch;
  } else if (r.value) {
    char buf[40];
    const char *v = fit(FONT_SMALL, r.value, 120, buf, sizeof buf);
    int vx = right - rd::textWidth(FONT_SMALL, v);
    rd::text(FONT_SMALL, vx, y + (h - rd::lineHeight(FONT_SMALL)) / 2, v, p.text2);
    if (r.valueSwatch >= 0) swatch(vx - 12, y + h / 2.f, 5, r.valueSwatch, fill);
    right = vx - (r.valueSwatch >= 0 ? 24 : 8);
  }

  char lb[48];
  const char *label = fit(FONT_LABEL, r.label, right - tx, lb, sizeof lb);
  if (sub) {
    char sb[64];
    const int subY = y + (small ? 17 : 27);
    rd::text(FONT_LABEL, tx, y + (small ? 1 : 7), label, p.text);
    int sx = tx;
    if (subSwatch >= 0) {
      swatch(tx + 5, subY + 8, 5, subSwatch, fill);
      sx += 16;
    }
    int subRight = right;
    if (r.subValue) {
      char facts[56];
      fit(FONT_SMALL, r.subValue, (right - sx) * 3 / 5, facts, sizeof facts);
      rd::textRight(FONT_SMALL, right, subY, facts, p.text2);
      subRight -= rd::textWidth(FONT_SMALL, facts) + 10;
    }
    rd::text(FONT_SMALL, sx, subY, fit(FONT_SMALL, sub, subRight - sx, sb, sizeof sb),
             sub == r.value ? INK() : p.text2);
  } else {
    rd::text(FONT_LABEL, tx, y + (h - rd::lineHeight(FONT_LABEL)) / 2, label, p.text);
  }
}

void scrollbar(int top, int count) {
  const Pal &p = P();
  int vis = visibleRows();
  if (count <= vis) return;
  int y0 = rowY(0), h = rowY(vis - 1) + rowHeight() - y0;
  int th = h * vis / count, ty = y0 + (h - th) * top / (count - vis);
  rd::fillRoundRect(W - 6, y0, 3, h, 1, p.surfSel);
  rd::fillRoundRect(W - 6, ty, 3, th, 1, INK());
}

// The compact home uses the same inset and spacing as the list screens.
void cardGrid(int i, const MenuItem &it, bool sel) {
  const Pal &p = P();
  constexpr int gap = 8, w = (M_W - gap) / 2, h = 103;
  const int x = M_X + (i % 2) * (w + gap);
  const int y = M_LIST_Y + (i / 2) * (h + gap);
  const uint16_t fill = sel ? p.surfSel : p.surf;
  const uint16_t ink = sel ? INK() : p.text2;
  rd::fillRoundRect(x, y, w, h, 8, fill);
  rd::strokeRoundRect(x, y, w, h, 8, 1, sel ? INK() : p.border);
  const int cx = x + w / 2, cy = y + 39;
  if (it.icon) {
    const AlphaMask *frame = iconFrame(it.icon, I40, sel);
    if (frame != &it.icon[I40] && it.icon == ICON_WIFI)
      rd::mask(it.icon[I40], cx - 20, cy - 20, ink, 72);
    rd::mask(*frame, cx - 20, cy - 20, ink);
  }
  rd::textCentered(FONT_LABEL, cx, y + 66, it.label, p.text);
}

// ------------------------------------------------------------------ screens
void drawMenuCards(const Menu &menu, int selected) {
  constexpr int gap = 12, bottom = 433, pad = 14, iconSize = 72;
  constexpr int iconX = M_X + pad + 4, textX = iconX + iconSize + pad + 3;
  const int cardH = (bottom - M_LIST_Y + gap) / menu.count - gap;
  const Pal &p = P();
  for (int i = 0; i < menu.count; ++i) {
    const MenuItem &item = menu.items[i];
    const bool sel = i == selected;
    const uint16_t tint = item.icon == ICON_ATTACK
        ? (settings.mode == MODE_LIGHT ? hex(0xA82742) : hex(0xFF657D)) : INK();
    const int y = M_LIST_Y + i * (cardH + gap), centerY = y + cardH / 2;
    rd::fillRoundRect(M_X, y, M_W, cardH, 10, sel ? p.surfSel : p.surf);
    rd::strokeRoundRect(M_X, y, M_W, cardH, 10, 1, sel ? tint : p.border);
    if (sel) rd::fillRoundRect(M_X + 4, centerY - 22, 2, 44, 1, tint);
    if (item.icon) rd::mask(item.icon[I72], iconX, centerY - iconSize / 2, sel ? tint : p.text2);
    rd::text(FONT_TITLE, textX, centerY - 24, item.label, p.text);
    if (item.subtitle) rd::text(FONT_SMALL, textX, centerY + 9, item.subtitle, p.text2);
    rd::mask(ICON_CHEVRON[I20], M_X + M_W - 29, centerY - 10, sel ? tint : p.text3);
  }
}

void drawMenu() {
  Level &L = stack[depth];
  const Menu *m = L.menu;
  if (compact() && depth == 0) {
    header(m->title, m->subtitle);
    for (int i = 0; i < m->count; ++i) cardGrid(i, m->items[i], i == L.sel);
    footer("move", "select", false);
    return;
  }
  header(m->title, m->subtitle);
  if (m->layout == MenuLayout::Cards) {
    drawMenuCards(*m, L.sel);
    footer("move", "select", depth > 0);
    return;
  }
  keepVisible(L.sel, L.top, m->count);
  int end = L.top + visibleRows();
  if (end > m->count) end = m->count;
  for (int i = L.top; i < end; i++) {
    Row row = rowForItem(m->items[i]);
    if (m->layout == MenuLayout::NumberedList) row.number = i + 1;
    rowModern(rowY(i - L.top), row, i == L.sel);
  }
  scrollbar(L.top, m->count);
  const MenuItem &cur = m->items[L.sel];
  const char *press = cur.kind == ItemKind::Toggle ? "toggle" : "select";
  footer("move", press, depth > 0);
}

// Big centered icon box used by placeholder / confirm / empty states.
void heroIcon(const AlphaMask *icon, int by, uint16_t tint) {
  const Pal &p = P();
  const int cx = W / 2, box = 116;
  rd::fillRoundRect(cx - box / 2, by, box, box, 30, rd::blend(A(), p.bg, 30));

  if (icon) rd::mask(icon[I72], cx - 36, by + 22, tint);
}

void drawPlaceholder() {
  const Pal &p = P();
  const bool attack = openItem->kind == ItemKind::AttackStub;
  header(openItem->label, openItem->subtitle);
  // Attacks are drawn in red so they read as a separate, inert section.
  const uint16_t tint = attack ? hex(0xE5374A) : INK();
  heroIcon(openItem->icon, 124, tint);
  if (attack) {
    rd::textCentered(FONT_TITLE, W / 2, 272, "Interface only", p.text);
    rd::textCentered(fSmall(), W / 2, 304, "Not built - this screen does not",
                     p.text2);
    rd::textCentered(fSmall(), W / 2, 324, "transmit anything.",
                     p.text2);
  } else {
    rd::textCentered(FONT_TITLE, W / 2, 284, "Not built yet", p.text);
    rd::textCentered(fSmall(), W / 2, 318, "Planned passive tool.", p.text2);
  }
  footer(nullptr, nullptr, true);
}

void drawSlider() {
  const Pal &p = P();
  const SliderSpec *s = (const SliderSpec *)openItem->ref;
  header(openItem->label, s->hint);
  const int v = s->get();
  char buf[8];
  snprintf(buf, sizeof buf, "%d%%", pct(v));
  rd::textCentered(FONT_BIG, W / 2, 150, buf, p.text);
  const int tx = 34, tw = W - 68, ty = 252, th = 10;
  rd::fillRoundRect(tx, ty, tw, th, 5, p.surfSel);
  const int fw = th + (tw - th) * v / 255;
  rd::fillRoundRect(tx, ty, fw, th, 5, A());
  const float kx = tx + fw - th / 2.f, ky = ty + th / 2.f;
  rd::fillCircle(kx, ky, 13, p.bg);
  rd::fillCircle(kx, ky, 10, A());
  rd::textCentered(FONT_SMALL, W / 2, 292, "Turn the knob to adjust", p.text2);
  footer("adjust", "done", true);
}

const OptionSpec *opt() { return (const OptionSpec *)openItem->ref; }

void drawOption() {
  const OptionSpec *o = opt();
  header(openItem->label, "Press to apply. Saved automatically.");
  const int n = o->count, cur = o->get();
  keepVisible(pickSel, pickTop, n);
  int end = pickTop + visibleRows();
  if (end > n) end = n;
  for (int i = pickTop; i < end; i++) {
    Row r;
    r.label = o->name(i);
    if (o->swatch) r.swatch = o->swatch(i);
    r.trail = (i == cur) ? TR_CHECK : TR_NONE;
    rowModern(rowY(i - pickTop), r, i == pickSel);
  }
  scrollbar(pickTop, n);
  footer("move", "apply", true);
}

void drawConfirm() {
  const Pal &p = P();
  const ActionSpec *a = (const ActionSpec *)openItem->ref;
  header(openItem->label, openItem->subtitle);
  heroIcon(openItem->icon, 132, INK());
  rd::textCentered(FONT_LABEL, W / 2, 284, a->confirm, p.text);
  rd::textCentered(fSmall(), W / 2, 318, "Press to confirm, BOOT to cancel",
                   p.text2);
  footer(nullptr, "confirm", true);
}

// Label/value table.
void drawInfoTable(int y0, const char *const *k, const char *const *v, int n, int accentRow) {
  const Pal &p = P();
  const int px = 12, pw = W - 24, rowH = 34, ph = n * rowH + 8;
  rd::fillRoundRect(px, y0, pw, ph, 14, p.surf);
  if (settings.mode == MODE_LIGHT) rd::strokeRoundRect(px, y0, pw, ph, 14, 1, p.border);
  for (int i = 0; i < n; i++) {
    int y = y0 + 4 + i * rowH;
    rd::text(FONT_SMALL, px + 16, y + 8, k[i], p.text2);
    char value[96];
    const int room = pw - 42 - rd::textWidth(FONT_SMALL, k[i]);
    rd::textRight(FONT_MONO, px + pw - 16, y + 9, fit(FONT_MONO, v[i], room, value, sizeof value),
                  i == accentRow ? INK() : p.text);
    if (i < n - 1) rd::fillRect(px + 16, y + rowH, pw - 32, 1, p.line);
  }
}

void drawAbout() {
  const Pal &p = P();
  const int cx = W / 2;
  // Branded header: the real skull logo + V3 wordmark instead of plain text.
  rd::mask(LOGO_MID, cx - LOGO_MID.w / 2, 36, p.text);
  rd::mask(WORDMARK_V3, cx - WORDMARK_V3.w / 2, 36 + LOGO_MID.h + 10, A());
  static const char *const k[7] = {"Firmware", "Built", "Board", "PSRAM",
                                   "Display", "SD card", "Theme"};
  char v[7][28];
  snprintf(v[0], 28, "v3.0.1");
  snprintf(v[1], 28, "%s", __DATE__);
  snprintf(v[2], 28, "ESP32-S3 N16R8");
  snprintf(v[3], 28, "%u MB", (unsigned)(ESP.getPsramSize() >> 20));
  snprintf(v[4], 28, "ILI9488 320x480");
  snprintf(v[5], 28, "%s", storageInfo().desc);
  snprintf(v[6], 28, "%s", THEMES[settings.theme].name);
  kit::infoTable(36 + LOGO_MID.h + 10 + WORDMARK_V3.h + 16, k, v, 7, 0);
  footer(nullptr, nullptr, true);
}

void drawStorage() {
  const Pal &p = P();
  const StorageInfo &s = storageInfo();
  header(openItem->label, s.mounted ? "microSD card" : "No card mounted");
  if (!s.mounted) {
    heroIcon(ICON_SD, 132, p.text3);
    rd::textCentered(FONT_TITLE, W / 2, 284, s.desc, p.text);
    rd::textCentered(fSmall(), W / 2, 318,
                     "Insert a FAT32 card, then Remount",
                     p.text2);
    footer(nullptr, nullptr, true);
    return;
  }
  static const char *const k[5] = {"Status", "Type", "Capacity", "Used", "Free"};
  char v[5][28];
  snprintf(v[0], 28, "Mounted");
  snprintf(v[1], 28, "%s, FAT", s.type);
  formatBytes(s.total, v[2], 28);
  formatBytes(s.used, v[3], 28);
  formatBytes(s.total - s.used, v[4], 28);
  const int y0 = 104;
  kit::infoTable(y0, k, v, 5, 0);

  // Usage bar
  const int by = y0 + 5 * 34 + 36;
  const int bx = 24, bw = W - 48;
  const int used = s.total ? (int)(bw * (double)s.used / (double)s.total) : 0;
  char pctBuf[24];
  snprintf(pctBuf, sizeof pctBuf, "%d%% used", s.total ? (int)(100.0 * s.used / s.total + 0.5) : 0);
  rd::fillRoundRect(bx, by, bw, 10, 5, p.surfSel);
  rd::fillRoundRect(bx, by, used > 10 ? used : 10, 10, 5, A());
  rd::text(FONT_SMALL, bx, by + 20, pctBuf, p.text2);

  footer(nullptr, nullptr, true);
}

void drawToast() {
  if (!toastMsg[0]) return;
  const uint32_t t = millis() - toastStart;
  if (t >= T_TOAST) return;
  const auto &p = P();
  const auto &icon = (toastIcon ? toastIcon : (toastErr ? ICON_ABOUT : ICON_CHECK))[I20];
  const uint16_t tint = toastErr ? (settings.mode == MODE_LIGHT ? hex(0xAF2037) : hex(0xFF657D)) : INK();
  char buf[48];
  const int pad = 10, gap = 7, h = 30;
  fit(FONT_SMALL, toastMsg, W - 24 - pad * 2 - icon.w - gap, buf, sizeof buf);
  const int w = pad * 2 + icon.w + gap + rd::textWidth(FONT_SMALL, buf);
  const int x = (W - w) / 2, y = rd::H - h - 4;
  rd::fillRect(0, y - 2, W, rd::H - y + 2, p.bg);
  rd::fillRoundRect(x, y, w, h, 9, p.surf);
  rd::strokeRoundRect(x, y, w, h, 9, 1, p.border);
  rd::mask(icon, x + pad, y + (h - icon.h) / 2, tint);
  rd::text(FONT_SMALL, x + pad + icon.w + gap, y + (h - rd::lineHeight(FONT_SMALL)) / 2,
           buf, p.text);
}

void render() {
  if (listMove.rowAt) {
    for (int i : {listMove.previous, listMove.next}) {
      const int y = rowY(i - listMove.top);
      rd::fillRect(0, y, W - 8, rowHeight(), P().bg);
      kit::Row row;
      listMove.rowAt(i, row);
      rowModern(y, row, i == listMove.next);
    }
    listMove.rowAt = nullptr;
    rd::flush();
    return;
  }
  rd::clear(P().bg);
  statusBar();
  switch (screen) {
    case Screen::Menu: drawMenu(); break;
    case Screen::Placeholder: drawPlaceholder(); break;
    case Screen::Slider: drawSlider(); break;
    case Screen::Option: drawOption(); break;
    case Screen::Confirm: drawConfirm(); break;
    case Screen::About: drawAbout(); break;
    case Screen::Storage: drawStorage(); break;
    case Screen::App: app->draw(); break;
  }
  drawToast();
  rd::flush();
}

// Which hover animation (if any) belongs to the current selection.
void updateHover() {
  const IconAnim *want = nullptr;
  if (screen == Screen::Menu && depth == 0) {
    const MenuItem &it = stack[0].menu->items[stack[0].sel];
    for (int i = 0; i < ICON_ANIM_COUNT; i++)
      if (ICON_ANIMS[i].icon == it.icon) want = &ICON_ANIMS[i];
  }
  if (want != hoverAnim) {
    hoverAnim = want;
    animStart = millis();
  }
}

void runAction(const MenuItem &it) {
  const ActionSpec *a = (const ActionSpec *)it.ref;
  const char *msg = a->run();
  if (msg) uiToast(msg);
}

void openItemAt(const MenuItem &it) {
  switch (it.kind) {
    case ItemKind::Submenu:
      if (it.ref && depth + 1 < MAX_DEPTH) {
        depth++;
        stack[depth] = {(const Menu *)it.ref, 0, 0};
      }
      return;
    case ItemKind::Toggle: {
      const ToggleSpec *t = (const ToggleSpec *)it.ref;
      t->set(!t->get());
      settingsSave();
      return;
    }
    case ItemKind::Action:
      if (((const ActionSpec *)it.ref)->confirm) {
        screen = Screen::Confirm;
        break;
      }
      runAction(it);
      return;
    case ItemKind::Placeholder:
    case ItemKind::AttackStub: screen = Screen::Placeholder; break;
    case ItemKind::Slider: screen = Screen::Slider; break;
    case ItemKind::About: screen = Screen::About; break;
    case ItemKind::StorageInfo: screen = Screen::Storage; break;
    case ItemKind::App:
      if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < MIN_APP_INTERNAL) {
        logHeap("app blocked");
        uiToast("!Low memory, restart device", ICON_ABOUT);
        return;
      }
      screen = Screen::App;
      openItem = &it;
      app = (const AppSpec *)it.ref;
      logHeap("app enter");
      if (app->enter) app->enter();
      logHeap("app ready");
      return;
    case ItemKind::Option:
      screen = Screen::Option;
      openItem = &it;
      pickSel = ((const OptionSpec *)it.ref)->get();
      pickTop = 0;
      return;
  }
  openItem = &it;
}

} // namespace

static void logHeap(const char *tag) {
  Serial.printf("heap %s: int free %u (max blk %u) / psram free %u\n", tag,
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
      (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
      (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

void uiOpenApp(const AppSpec *a) {
  if (!a) return;
  if (app && app->exit) { app->exit(); logHeap("app exit"); }
  app = a;
  screen = Screen::App;
  openItem = nullptr;
  logHeap("app enter");
  if (app->enter) app->enter();
  invalidate();
}

void uiBegin() {
  if (app && app->exit) { app->exit(); logHeap("app exit"); }
  app = nullptr;
  depth = 0;
  stack[0] = {&MAIN_MENU, 0, 0};
  screen = Screen::Menu;
  updateHover();
  invalidate();
}

void uiSystemNotice(const char *msg) {
  snprintf(systemMsg, sizeof systemMsg, "%s", msg);
  systemStart = millis();
  noticeAlpha = 0;
  invalidate();
  wakeForNotification();
}

void uiToast(const char *msg, const AlphaMask *icon) {
  toastErr = msg[0] == '!';
  snprintf(toastMsg, sizeof toastMsg, "%s", msg + (toastErr ? 1 : 0));
  toastIcon = icon;
  toastStart = millis();
  invalidate();
  wakeForNotification();
}

void uiMove(int steps) {
  if (!steps) return;
  // If another input already moved the cursor this frame, redraw from the
  // final selection so neither previously selected row can be left behind.
  if (dirty) listMove.rowAt = nullptr;
  switch (screen) {
    case Screen::Menu: {
      Level &L = stack[depth];
      // Wrap around: scrolling past the top rolls to the bottom and vice versa.
      const int n = L.menu->count;
      if (n > 0) L.sel = ((L.sel + steps) % n + n) % n;
      break;
    }
    case Screen::Option: {
      const int n = opt()->count;
      if (n > 0) pickSel = ((pickSel + steps) % n + n) % n;
      break;
    }
    case Screen::Slider: {
      const SliderSpec *s = (const SliderSpec *)openItem->ref;
      s->set(constrain(s->get() + steps * s->step, s->min, 255));
      break;
    }
    case Screen::App:
      if (app->move) app->move(steps);
      break;
    default:
      return;
  }
  updateHover();
  dirty = true;
}

void uiSelect() {
  switch (screen) {
    case Screen::Menu: {
      Level &L = stack[depth];
      openItemAt(L.menu->items[L.sel]);
      break;
    }
    case Screen::Option:
      opt()->set(pickSel);
      settingsSave();
      break;
    case Screen::Slider:
      settingsSave();
      screen = Screen::Menu;
      break;
    case Screen::Confirm:
      screen = Screen::Menu;
      runAction(*openItem);
      break;
    case Screen::App:
      if (app->select) app->select();
      break;
    default:
      return;
  }
  updateHover();
  invalidate();
}

void uiHold(int which) {
  if (which == 1) { // BOOT long-press: jump home from anywhere, closing any
    uiBegin();      // open app first (its exit() stops that app's radios).
    return;
  }
  if (screen == Screen::App && app && app->hold) {
    app->hold(which);
    updateHover();
    invalidate();
  }
}

void uiBack() {
  if (screen == Screen::App) {
    if (!app->back || !app->back()) { // app didn't handle it: close the app
      if (app->exit) app->exit();
      logHeap("app exit");
      app = nullptr;
      screen = Screen::Menu;
    }
    updateHover();
    invalidate();
    return;
  }
  if (screen != Screen::Menu) {
    if (screen == Screen::Slider) settingsSave();
    screen = Screen::Menu;
  } else if (depth > 0) {
    depth--;
  } else {
    return;
  }
  updateHover();
  invalidate();
}

void uiTick() {
  const uint32_t now = millis();
  if (screen == Screen::App && app->tick && app->tick()) invalidate();
  if (hoverAnim && (int32_t)(now - nextAnimAt) >= 0) {
    invalidate();
    nextAnimAt = now + hoverAnim->frameMs - (now - animStart) % hoverAnim->frameMs;
  }
  const bool barChanged = updateBar(millis());
  if (barChanged && (!dirty || listMove.rowAt)) {
    statusBar();
    if (!dirty) rd::flush();
  }
  if (toastMsg[0] && millis() - toastStart >= T_TOAST) {
    toastMsg[0] = 0;
    invalidate();
  }
  if (!dirty) return;
  dirty = false;
  if (!framesToTime) {
    render();
    return;
  }
  const uint32_t t0 = micros();
  render();
  --framesToTime;
  Serial.printf("ui: render + flush %lu us\r\n", (unsigned long)(micros() - t0));
}

void uiTimeFrames() { framesToTime = 20; }

void uiInvalidate() { invalidate(); }

void uiBusy(const char *msg) {
  const Pal &p = P();
  const int w = W - 64, h = 120, x = 32, y = (rd::H - h) / 2;
  rd::fillRoundRect(x - 2, y - 2, w + 4, h + 4, 18, p.border);
  rd::fillRoundRect(x, y, w, h, 16, p.surf);
  rd::mask(ICON_SD[I40], W / 2 - ICON_SD[I40].w / 2, y + 16, INK());
  rd::textCentered(FONT_LABEL, W / 2, y + 66, msg, p.text);
  rd::textCentered(FONT_SMALL, W / 2, y + 92, "Don't remove the card", p.text2);

  rd::flush();
  invalidate();
}

void uiStorageChanged() {
  if (screen == Screen::App && app == &FILES_APP) filesAppStorageChanged();
  const bool mounted = storageInfo().mounted;
  uiSystemNotice(mounted ? "SD mounted" : "SD removed");
}

void uiAppRedraw() { invalidate(); }

bool uiKeepAwake() { return screen == Screen::App && app && app->keepAwake && app->keepAwake(); }

// ------------------------------------------------------------ kit (public)
namespace kit {
const Pal &pal() { return P(); }
uint16_t accent() { return A(); }
uint16_t ink() { return INK(); }
void header(const char *title, const char *sub) { ::header(title, sub); }
void footer(const char *turn, const char *press, bool back) { ::footer(turn, press, back); }
void row(int y, const Row &r, bool sel) { rowModern(y, r, sel); }
int rowY(int k) { return ::rowY(k); }
int rowHeight() { return ::rowHeight(); }
int visibleRows() { return ::visibleRows(); }
void keepVisible(int sel, int &top, int count) { ::keepVisible(sel, top, count); }
void scrollbar(int top, int count) { ::scrollbar(top, count); }
void list(int sel, int &top, int count, void (*rowAt)(int i, Row &r)) {
  ::keepVisible(sel, top, count);
  int end = top + ::visibleRows();
  if (end > count) end = count;
  for (int i = top; i < end; i++) {
    Row r;
    rowAt(i, r);
    rowModern(::rowY(i - top), r, i == sel);
  }
  ::scrollbar(top, count);
}
void moveList(int steps, int &sel, int top, int count, void (*rowAt)(int i, Row &r)) {
  if (count <= 0) return;
  const int next = constrain(sel + steps, 0, count - 1);
  const int end = top + visibleRows();
  if (!dirty && !toastMsg[0] && next != sel && sel >= top && sel < end &&
      next >= top && next < end) {
    listMove = {sel, next, top, rowAt};
  }
  sel = next;
}
void heroIcon(const AlphaMask *icon, int by, uint16_t tint) { ::heroIcon(icon, by, tint); }
int infoTable(int y0, const char *const *k, const char *const *v, int n, int accentRow) {
  drawInfoTable(y0, k, v, n, accentRow);
  return y0 + n * 34 + 8;
}
void message(const AlphaMask *icon, const char *title, const char *line, uint16_t tint) {
  ::heroIcon(icon, 132, tint);
  rd::textCentered(FONT_TITLE, W / 2, 284, title, P().text);
  if (line) rd::textCentered(::fSmall(), W / 2, 318, line, P().text2);
}
void signalBars(int x, int y, int h, int bars, uint16_t on, uint16_t off) { signalBarsAt(x, y, h, bars, on, off); }
int contentTop() { return 104; }
int contentBottom() { return 440; }
const AAFont &fBody() { return FONT_LABEL; }
const AAFont &fSmall() { return ::fSmall(); }
const AAFont &fBig() { return FONT_BIG; }
const char *fit(const AAFont &f, const char *s, int maxW, char *buf, int n) { return ::fit(f, s, maxW, buf, n); }
} // namespace kit
