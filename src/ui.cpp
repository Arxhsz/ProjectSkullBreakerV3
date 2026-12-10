// Project Skull Breaker v3 — menu UI. See include/ui.h.
//
// Every change marks the UI dirty; uiTick() redraws the whole screen into
// the PSRAM framebuffer and rd::flush() sends only the pixels that changed.
//
// All layouts share one screen model:
//   Modern List — rounded cards, icons, subtitles, Russo One / Chakra Petch.
//   Classic V2  — the Project-SKULLBREAKER-v2 look (its 5x7 pixel font,
//                 hairline rows, outlined selection, 2-column home cards),
//                 scaled from 240x320 to 320x480.
//   Modern Compact — V2's home grid, eight-row lists and modern styling.
// All support dark and light mode and every theme.

#include "ui.h"
#include <Arduino.h>
#include <string.h>
#include "render.h"
#include "settings.h"
#include "storage.h"
#include "ui_kit.h"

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
// Classic: V2's exact greys (MainMenu.cpp kBlack..kLabel), dark and light.
constexpr Pal CLASSIC_DARK = {hex(0x000000), hex(0x080808), hex(0x0F0F0F), hex(0x1E1E1E), hex(0x1E1E1E),
                              hex(0xEEEEEE), hex(0xC6C6C6), hex(0x7A7A7A), hex(0x323232), hex(0x080808)};
constexpr Pal CLASSIC_LIGHT = {hex(0xF4F4F4), hex(0xECECEC), hex(0xD6D6D6), hex(0xA8A8A8), hex(0xB0B0B0),
                               hex(0x101010), hex(0x242424), hex(0x525252), hex(0x848484), hex(0xE8E8E8)};

bool classic() { return settings.layout == LAYOUT_CLASSIC; }
bool compact() { return settings.layout == LAYOUT_MODERN_COMPACT; }
const Pal &P() {
  bool light = settings.mode == MODE_LIGHT;
  if (classic()) return light ? CLASSIC_LIGHT : CLASSIC_DARK;
  return light ? MODERN_LIGHT : MODERN_DARK;
}
uint16_t A() { return accent565(); }
uint16_t INK() { return accentInk(); }

enum IconSize { I20 = 0, I24 = 1, I40 = 2, I72 = 3 };

// ------------------------------------------------------------- geometry
// Modern
constexpr int M_LIST_Y = 108, M_ROW_H = 58, M_ROW_PITCH = 66, M_VISIBLE = 5;
constexpr int COMPACT_ROW_H = 38, COMPACT_ROW_PITCH = 41, COMPACT_VISIBLE = 8;
constexpr int M_X = 12, M_W = W - 24;
// Classic (V2 x 4/3 horizontally, x 1.5 vertically)
constexpr int C_BAR_H = 28;
constexpr int C_X = 13, C_W = W - 26;
constexpr int C_LIST_Y = 92, C_ROW_H = 30, C_ROW_PITCH = 34, C_VISIBLE = 10;
// V2: 104x60 cards at x 10/126, rows y 68/135/202 -> scaled 139x90, rows 102/202/302
constexpr int C_CARD_W = 139, C_CARD_H = 90, C_CARD_X2 = 168, C_CARD_GAP = 10;
constexpr int C_CARD_Y[2] = {102, 202};
constexpr int C_WIDE_H = 62;
constexpr int C_FOOT_Y = 440;

constexpr int MAX_DEPTH = 6;
constexpr int MAX_FILES = 64;

// ---------------------------------------------------------------- state
struct Level {
  const Menu *menu;
  int sel, top;
};
Level stack[MAX_DEPTH];
int depth = 0;

enum class Screen : uint8_t { Menu, Placeholder, Option, Slider, Confirm, About, Storage, Files, App };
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

// Notification banner: slides down over the status bar, holds, slides up.
char toastMsg[48] = "";
uint32_t toastStart = 0;
bool toastErr = false;
const AlphaMask *toastIcon = nullptr;
constexpr uint32_t T_SLIDE = 200, T_HOLD = 2600;
constexpr uint32_t T_TOAST = T_SLIDE + T_HOLD + T_SLIDE;
constexpr uint16_t ERR_RED = hex(0xE5374A);

// File browser
char filePath[128] = "/";
DirEntry files[MAX_FILES];
int fileCount = 0; // -1 = can't open
int fileSel = 0, fileTop = 0;

// Hover animation
const IconAnim *hoverAnim = nullptr;
uint32_t animStart = 0;
uint32_t nextAnimAt = 0;

// ---------------------------------------------------------------- fonts
const AAFont &fSmall() { return classic() ? FONT_PX2 : FONT_SMALL; }

int visibleRows() { return classic() ? C_VISIBLE : compact() ? COMPACT_VISIBLE : M_VISIBLE; }
int rowHeight() { return classic() ? C_ROW_H : compact() ? COMPACT_ROW_H : M_ROW_H; }
int rowY(int k) {
  if (classic()) return C_LIST_Y + k * C_ROW_PITCH;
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
int battery(int rightX, int cy, uint16_t c, const AAFont &f) {
  // Placeholder: no fuel gauge wired yet, so an empty cell and "--%".
  const int bw = classic() ? 24 : 22, bh = classic() ? 12 : 11;
  const int bx = rightX - bw - 2, by = cy - bh / 2;
  rd::strokeRoundRect(bx, by, bw, bh, 2, classic() ? 1 : 2, c);
  rd::fillRoundRect(bx + bw, cy - 2, 2, 4, 1, c);
  const int tx = bx - 6 - rd::textWidth(f, "--%");
  rd::textRight(f, bx - 6, cy - rd::lineHeight(f) / 2 + (classic() ? 2 : 0), "--%", c);
  return tx; // left edge of the whole battery group
}

// V2-style SD card glyph (22x20 pixel art). Dim = no card, red = pulled.
void sdStatus(int x, int y, uint16_t c) { rd::mask(SD_STATUS, x, y, c); }

constexpr int BAR_H = 32; // Modern top bar height
void statusBar() {
  const Pal &p = P();
  const bool sd = storageInfo().mounted;
  const bool light = settings.mode == MODE_LIGHT;
  const uint16_t sdCol = storageInfo().removed ? hex(0xFF4D5E) : (sd ? p.text : p.text3);
  if (classic()) {
    rd::fillRect(0, 0, W, C_BAR_H, p.bar);
    rd::fillRect(0, C_BAR_H - 1, W, 1, p.line);
    const int cy = C_BAR_H / 2;
    sdStatus(9, cy - SD_STATUS.h / 2, sdCol);
    battery(W - 9, cy, p.text2, FONT_PX2);
    return;
  }
  // Modern: a defined bar (subtle fill + hairline) so it doesn't float.
  const int cy = BAR_H / 2 - 1;
  rd::fillRect(0, 0, W, BAR_H, rd::blend(p.surf, p.bg, 120));
  rd::fillRect(0, BAR_H - 1, W, 1, p.line);
  // left: brand
  rd::mask(LOGO_SMALL, 14, cy - LOGO_SMALL.h / 2, light ? INK() : A());
  rd::text(FONT_SMALL, 14 + LOGO_SMALL.w + 9, cy - rd::lineHeight(FONT_SMALL) / 2, "SKULL BREAKER",
           p.text2, 2);
  // right: SD icon grouped with the battery
  const int bx = battery(W - 14, cy, p.text2, FONT_SMALL);
  sdStatus(bx - 13 - SD_STATUS.w, cy - SD_STATUS.h / 2, sdCol);
}

void header(const char *title, const char *sub) {
  const Pal &p = P();
  if (classic()) {
    rd::text(FONT_PX2, C_X, 40, title, p.text);
    if (sub) rd::text(FONT_PX2, C_X, 62, sub, p.text2);
    rd::fillRect(C_X, 84, C_W, 1, p.line);
    return;
  }
  rd::text(FONT_TITLE, 16, 44, title, p.text);
  if (sub) rd::text(FONT_SMALL, 16, 76, sub, p.text2);
}

// Footer hints. turn/press may be nullptr; back = show the BOOT hint.
void footer(const char *turn, const char *press, bool back) {
  const Pal &p = P();
  if (classic()) {
    rd::fillRect(C_X, C_FOOT_Y, C_W, 1, p.line);
    char left[24] = "", right[24] = "";
    if (back) snprintf(left, sizeof left, "BOOT: BACK");
    else if (turn) snprintf(left, sizeof left, "TURN: %s", turn);
    if (press) snprintf(right, sizeof right, "SELECT: %s", press);
    else if (turn && back) snprintf(right, sizeof right, "TURN: %s", turn);
    rd::text(FONT_PX2, C_X + 2, C_FOOT_Y + 13, left, p.text2);
    rd::textRight(FONT_PX2, W - C_X - 2, C_FOOT_Y + 13, right, p.text2);
    return;
  }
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
void switchModern(int rightX, int cy, bool on, bool onAccentRow) {
  const Pal &p = P();
  const int w = 40, h = 24, x = rightX - w, y = cy - h / 2;
  uint16_t track, knob;
  if (onAccentRow) {
    track = on ? onAccent() : rd::blend(onAccent(), A(), 70);
    knob = A();
  } else {
    track = on ? A() : p.surfSel;
    knob = on ? onAccent() : p.text3;
  }
  rd::fillRoundRect(x, y, w, h, h / 2, track);
  rd::fillCircle(on ? x + w - h / 2.f : x + h / 2.f, cy, 8, knob);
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
  const int h = rowHeight(), radius = small ? 9 : 14;
  const uint16_t a = A();
  const uint16_t fg = sel ? onAccent() : p.text;
  const uint16_t fg2 = sel ? rd::blend(onAccent(), a, 170) : p.text2;
  rd::fillRoundRect(M_X, y, M_W, h, radius, sel ? a : p.surf);
  if (!sel && settings.mode == MODE_LIGHT) rd::strokeRoundRect(M_X, y, M_W, h, radius, 1, p.border);

  int tx = M_X + 18;
  if (r.icon || r.swatch >= 0 || r.bars >= 0) {
    const int tile = small ? 30 : 40;
    const int bx = M_X + 9, by = y + (h - tile) / 2;
    rd::fillRoundRect(bx, by, tile, tile, small ? 8 : 11,
                      sel ? rd::blend(onAccent(), a, 40) : rd::blend(a, p.surf, 30));
    if (r.bars >= 0)
      signalBarsAt(bx + (tile - 20) / 2, by + (tile - 20) / 2, 20, r.bars, sel ? onAccent() : INK(),
                   sel ? rd::blend(onAccent(), a, 80) : rd::blend(INK(), p.surf, 60));
    else if (r.icon) {
      const int inset = (tile - 24) / 2;
      rd::mask(*iconFrame(r.icon, I24, sel), bx + inset, by + inset, sel ? onAccent() : INK());
    } else swatch(bx + tile / 2, by + tile / 2, small ? 8 : 11, r.swatch, sel ? a : p.surf);
    tx = bx + tile + (small ? 9 : 13);
  }

  int right = M_X + M_W - 14;
  if (r.trail == TR_CHEVRON) {
    rd::mask(ICON_CHEVRON[I20], right - 14, y + (h - 20) / 2, sel ? onAccent() : p.text3);
    right -= 24;
  } else if (r.trail == TR_CHECK) {
    rd::mask(ICON_CHECK[I24], right - 22, y + (h - 24) / 2, sel ? onAccent() : INK());
    right -= 32;
  }
  if (r.toggle >= 0) {
    switchModern(right, y + h / 2, r.toggle, sel);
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
    rd::text(FONT_SMALL, vx, y + (h - rd::lineHeight(FONT_SMALL)) / 2, v, fg2);
    if (r.valueSwatch >= 0) swatch(vx - 12, y + h / 2.f, 5, r.valueSwatch, sel ? a : p.surf);
    right = vx - (r.valueSwatch >= 0 ? 24 : 8);
  }

  char lb[48];
  const char *label = fit(FONT_LABEL, r.label, right - tx, lb, sizeof lb);
  if (sub) {
    char sb[64];
    const int subY = y + (small ? 20 : 33);
    rd::text(FONT_LABEL, tx, y + (small ? 1 : 9), label, fg);
    int sx = tx;
    if (subSwatch >= 0) {
      swatch(tx + 5, subY + 8, 5, subSwatch, sel ? a : p.surf);
      sx += 16;
    }
    rd::text(FONT_SMALL, sx, subY, fit(FONT_SMALL, sub, right - sx, sb, sizeof sb),
             (sub == r.value && !sel) ? INK() : fg2);
  } else {
    rd::text(FONT_LABEL, tx, y + (h - rd::lineHeight(FONT_LABEL)) / 2, label, fg);
  }
}

// V2 row: label only, value right, thin chevron; selected = filled + outlined.
void rowClassic(int y, const Row &r, bool sel) {
  const Pal &p = P();
  const int x = C_X, w = C_W, h = C_ROW_H;
  if (sel) {
    rd::fillRoundRect(x, y, w, h, 5, p.surfSel);
    rd::strokeRoundRect(x, y, w, h, 5, 1, INK());
  } else {
    rd::fillRect(x + 5, y + h - 1, w - 10, 1, p.line);
  }
  const int ty = y + (h - 14) / 2;
  int tx = x + 9;
  if (r.swatch >= 0) {
    rd::fillRect(tx, ty, 14, 14, hex(r.swatch));
    tx += 24;
  } else if (r.bars >= 0) {
    signalBarsAt(tx, ty, 14, r.bars, sel ? INK() : p.text, p.text3);
    tx += 24;
  }
  int right = x + w - 8;
  if (r.trail == TR_CHEVRON) {
    rd::mask(ICON_CHEVRON_THIN[I24], right - 18, y + (h - 24) / 2, sel ? p.text : p.text3);
    right -= 22;
  } else if (r.trail == TR_CHECK) {
    rd::mask(ICON_CHECK[I20], right - 20, y + (h - 20) / 2, INK());
    right -= 28;
  }
  if (r.toggle >= 0) {
    const char *v = r.toggle ? "ON" : "OFF";
    right = rd::textWidth(FONT_PX2, v);
    rd::textRight(FONT_PX2, x + w - 10, ty, v, r.toggle ? INK() : p.text2);
    right = x + w - 10 - right - 12;
  } else if (r.value) {
    char buf[40];
    // The value keeps its full width; the label gets shortened instead
    // (but always keeps at least ~10 characters).
    const int labelW = min(rd::textWidth(FONT_PX2, r.label), 120);
    const int labelSpace = r.compactValue ? min(labelW + 16, 30) : labelW + 16;
    const int room = right - (tx + labelSpace) - (r.valueSwatch >= 0 ? 18 : 0);
    const AAFont &font = r.compactValue ? FONT_MONO : FONT_PX2;
    const char *v = fit(font, r.value, room > 48 ? room : 48, buf, sizeof buf);
    int vx = right - rd::textWidth(font, v);
    rd::text(font, vx, ty + (FONT_PX2.ascent - font.ascent), v, p.text2);
    if (r.valueSwatch >= 0) rd::fillRect(vx - 18, ty + 2, 10, 10, hex(r.valueSwatch));
    right = vx - (r.valueSwatch >= 0 ? 26 : 12);
  }
  char lb[48];
  rd::text(FONT_PX2, tx, ty, fit(FONT_PX2, r.label, right - tx, lb, sizeof lb), sel ? p.text : p.label);
}

void drawRow(int y, const Row &r, bool sel) {
  if (classic()) rowClassic(y, r, sel);
  else rowModern(y, r, sel);
}

void scrollbar(int top, int count) {
  const Pal &p = P();
  int vis = visibleRows();
  if (count <= vis) return;
  int y0 = rowY(0), h = rowY(vis - 1) + rowHeight() - y0;
  int th = h * vis / count, ty = y0 + (h - th) * top / (count - vis);
  if (classic()) {
    rd::fillRect(W - 6, ty, 2, th, p.text);
    return;
  }
  rd::fillRoundRect(W - 6, y0, 3, h, 1, p.surfSel);
  rd::fillRoundRect(W - 6, ty, 3, th, 1, A());
}

// V2's two-column module cards, with a full-width last card for odd counts.
void cardGrid(int i, int count, const MenuItem &it, bool sel) {
  const Pal &p = P();
  const bool wide = (count % 2 == 1) && (i == count - 1); // odd count: last card spans
  int x, y, w, h;
  if (wide) {
    x = C_X, w = C_W, h = C_WIDE_H;
    y = C_CARD_Y[0] + (count / 2) * (C_CARD_H + C_CARD_GAP);
  } else {
    x = (i % 2) ? C_CARD_X2 : C_X, w = C_CARD_W, h = C_CARD_H;
    y = C_CARD_Y[0] + (i / 2) * (C_CARD_H + C_CARD_GAP);
  }
  if (compact()) {
    const uint16_t fill = sel ? A() : p.surf;
    const uint16_t ink = sel ? onAccent() : INK();
    rd::fillRoundRect(x, y, w, h, 14, fill);
    if (!sel && settings.mode == MODE_LIGHT) rd::strokeRoundRect(x, y, w, h, 14, 1, p.border);
    const int cx = wide ? x + 32 : x + w / 2;
    const int cy = y + (wide ? h / 2 : 34);
    rd::fillRoundRect(cx - 22, cy - 22, 44, 44, 11, rd::blend(ink, fill, 35));
    if (it.icon) rd::mask(*iconFrame(it.icon, I40, sel), cx - 20, cy - 20, ink);
    if (wide) {
      rd::text(FONT_LABEL, x + 66, y + (h - rd::lineHeight(FONT_LABEL)) / 2, it.label,
               sel ? ink : p.text);
    } else {
      rd::textCentered(FONT_LABEL, cx, y + 61, it.label, sel ? ink : p.text);
    }
    return;
  }
  rd::fillRoundRect(x, y, w, h, 9, sel ? p.surfSel : p.surf);
  rd::strokeRoundRect(x, y, w, h, 9, 1, sel ? INK() : p.border);
  if (sel) rd::fillRect(x + 4, y + 14, 3, h - 28, INK()); // V2's focus rail
  const uint16_t ic = sel ? INK() : p.text;
  const uint16_t lc = sel ? p.text : p.label;
  if (wide) {
    const int lw = rd::textWidth(FONT_PX2, it.label);
    const int gx = x + (w - (40 + 16 + lw)) / 2;
    if (it.icon) rd::mask(*iconFrame(it.icon, I40, sel), gx, y + (h - 40) / 2, ic);
    rd::text(FONT_PX2, gx + 56, y + (h - 14) / 2, it.label, lc);
  } else {
    if (it.icon) rd::mask(*iconFrame(it.icon, I40, sel), x + (w - 40) / 2, y + 11, ic);
    rd::fillRect(x + 20, y + 60, w - 40, 1, p.text3);
    rd::textCentered(FONT_PX2, x + w / 2, y + 69, it.label, lc);
  }
}

// ------------------------------------------------------------------ screens
void drawMenu() {
  Level &L = stack[depth];
  const Menu *m = L.menu;
  const Pal &p = P();
  if ((classic() || compact()) && depth == 0) {
    if (classic()) {
      rd::text(FONT_PX3, C_X, 38, "SKULLBREAKER", p.text);
      rd::text(FONT_PX2, C_X + 1, 66, "V3 // SELECT MODULE", p.text2);
      rd::fillRect(C_X, 90, C_W, 1, p.line);
    } else {
      header(m->title, m->subtitle);
    }
    for (int i = 0; i < m->count; i++) cardGrid(i, m->count, m->items[i], i == L.sel);
    footer(classic() ? "MOVE" : "move", classic() ? "OPEN" : "select", false);
    return;
  }
  header(m->title, m->subtitle);
  keepVisible(L.sel, L.top, m->count);
  int end = L.top + visibleRows();
  if (end > m->count) end = m->count;
  for (int i = L.top; i < end; i++) drawRow(rowY(i - L.top), rowForItem(m->items[i]), i == L.sel);
  scrollbar(L.top, m->count);
  const MenuItem &cur = m->items[L.sel];
  const char *press = cur.kind == ItemKind::Toggle ? "toggle" : "select";
  if (classic()) press = cur.kind == ItemKind::Toggle ? "SET" : "OPEN"; // V2 footer: <= 5 letters
  footer(classic() ? "MOVE" : "move", press, depth > 0);
}

// Big centered icon box used by placeholder / confirm / empty states.
void heroIcon(const AlphaMask *icon, int by, uint16_t tint) {
  const Pal &p = P();
  const int cx = W / 2, box = 116;
  if (classic()) {
    rd::fillRoundRect(cx - box / 2, by, box, box, 9, p.surf);
    rd::strokeRoundRect(cx - box / 2, by, box, box, 9, 1, p.border);
  } else {
    rd::fillRoundRect(cx - box / 2, by, box, box, 30, rd::blend(A(), p.bg, 30));
  }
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
    rd::textCentered(classic() ? FONT_PX2 : FONT_TITLE, W / 2, 272, "Interface only", p.text);
    rd::textCentered(fSmall(), W / 2, 304, classic() ? "NOT BUILT - DOES NOT" : "Not built - this screen does not",
                     p.text2);
    rd::textCentered(fSmall(), W / 2, classic() ? 324 : 324, classic() ? "TRANSMIT ANYTHING" : "transmit anything.",
                     p.text2);
  } else {
    rd::textCentered(classic() ? FONT_PX2 : FONT_TITLE, W / 2, 284, "Not built yet", p.text);
    rd::textCentered(fSmall(), W / 2, 318, classic() ? "PLACEHOLDER MODULE" : "Planned passive tool.", p.text2);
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
  if (classic()) {
    rd::textCentered(FONT_PX3, W / 2, 170, buf, p.text);
    // V2-style segmented bar
    const int segs = 20, sx = C_X + 6, sw = C_W - 12, gap = 3, segW = (sw - gap * (segs - 1)) / segs;
    const int lit = (v * segs + 254) / 255;
    for (int i = 0; i < segs; i++)
      rd::fillRect(sx + i * (segW + gap), 230, segW, 22, i < lit ? INK() : p.surfSel);
    rd::textCentered(FONT_PX2, W / 2, 290, "TURN TO ADJUST", p.text2);
    footer("ADJUST", "DONE", true);
    return;
  }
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
  header(openItem->label, classic() ? "PRESS TO APPLY" : "Press to apply. Saved automatically.");
  const int n = o->count, cur = o->get();
  keepVisible(pickSel, pickTop, n);
  int end = pickTop + visibleRows();
  if (end > n) end = n;
  for (int i = pickTop; i < end; i++) {
    Row r;
    r.label = o->name(i);
    if (o->swatch) r.swatch = o->swatch(i);
    else if (!classic()) r.icon = openItem->icon;
    r.trail = (i == cur) ? TR_CHECK : TR_NONE;
    drawRow(rowY(i - pickTop), r, i == pickSel);
  }
  scrollbar(pickTop, n);
  footer(classic() ? "MOVE" : "move", classic() ? "APPLY" : "apply", true);
}

void drawConfirm() {
  const Pal &p = P();
  const ActionSpec *a = (const ActionSpec *)openItem->ref;
  header(openItem->label, openItem->subtitle);
  heroIcon(openItem->icon, 132, INK());
  rd::textCentered(classic() ? FONT_PX2 : FONT_LABEL, W / 2, 284, a->confirm, p.text);
  rd::textCentered(fSmall(), W / 2, 318, classic() ? "PRESS TO CONFIRM" : "Press to confirm, BOOT to cancel",
                   p.text2);
  footer(nullptr, classic() ? "OK" : "confirm", true);
}

// Label/value table, V2 drawInfoRow style in Classic, a card in Modern.
void infoTable(int y0, const char *const *k, char (*v)[28], int n, int accentRow) {
  const Pal &p = P();
  if (classic()) {
    const int pitch = 34;
    for (int i = 0; i < n; i++) {
      int y = y0 + i * pitch;
      rd::text(FONT_PX2, C_X + 3, y + 9, k[i], p.label);
      char b[28];
      const int room = C_W - 6 - rd::textWidth(FONT_PX2, k[i]) - 16;
      rd::textRight(FONT_PX2, W - C_X - 3, y + 9, fit(FONT_PX2, v[i], room, b, sizeof b),
                    i == accentRow ? INK() : p.text2);
      rd::fillRect(C_X + 1, y + pitch - 4, C_W - 2, 1, p.line);
    }
    return;
  }
  const int px = 12, pw = W - 24, rowH = 34, ph = n * rowH + 8;
  rd::fillRoundRect(px, y0, pw, ph, 14, p.surf);
  if (settings.mode == MODE_LIGHT) rd::strokeRoundRect(px, y0, pw, ph, 14, 1, p.border);
  for (int i = 0; i < n; i++) {
    int y = y0 + 4 + i * rowH;
    rd::text(FONT_SMALL, px + 16, y + 8, k[i], p.text2);
    rd::textRight(FONT_MONO, px + pw - 16, y + 9, v[i], i == accentRow ? INK() : p.text);
    if (i < n - 1) rd::fillRect(px + 16, y + rowH, pw - 32, 1, p.line);
  }
}

void drawAbout() {
  header(openItem->label, "Project Skull Breaker v3");
  static const char *const k[9] = {"Firmware", "Built", "Board", "PSRAM", "Display",
                                   "SD card", "Theme", "Layout", "Mode"};
  char v[9][28];
  snprintf(v[0], 28, "v3.0-dev");
  snprintf(v[1], 28, "%s", __DATE__);
  snprintf(v[2], 28, "ESP32-S3 N16R8");
  snprintf(v[3], 28, "%u MB", (unsigned)(ESP.getPsramSize() >> 20));
  snprintf(v[4], 28, "ST7796 320x480");
  snprintf(v[5], 28, "%s", storageInfo().desc);
  snprintf(v[6], 28, "%s", THEMES[settings.theme].name);
  snprintf(v[7], 28, "%s", LAYOUT_NAMES[settings.layout]);
  snprintf(v[8], 28, "%s", MODE_NAMES[settings.mode]);
  infoTable(classic() ? 92 : 104, k, v, 9, 0);
  footer(nullptr, nullptr, true);
}

void drawStorage() {
  const Pal &p = P();
  const StorageInfo &s = storageInfo();
  header(openItem->label, s.mounted ? "microSD card" : "No card mounted");
  if (!s.mounted) {
    heroIcon(ICON_SD, 132, p.text3);
    rd::textCentered(classic() ? FONT_PX2 : FONT_TITLE, W / 2, 284, s.desc, p.text);
    rd::textCentered(fSmall(), W / 2, 318,
                     classic() ? "INSERT CARD, THEN REMOUNT" : "Insert a FAT32 card, then Remount",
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
  const int y0 = classic() ? 92 : 104;
  infoTable(y0, k, v, 5, 0);

  // Usage bar
  const int by = classic() ? y0 + 5 * 34 + 24 : y0 + 5 * 34 + 8 + 28;
  const int bx = classic() ? C_X + 3 : 24, bw = classic() ? C_W - 6 : W - 48;
  const int used = s.total ? (int)(bw * (double)s.used / (double)s.total) : 0;
  char pctBuf[24];
  snprintf(pctBuf, sizeof pctBuf, "%d%% used", s.total ? (int)(100.0 * s.used / s.total + 0.5) : 0);
  if (classic()) {
    rd::fillRect(bx, by, bw, 14, p.surfSel);
    rd::fillRect(bx, by, used > 2 ? used : 2, 14, INK());
    rd::text(FONT_PX2, bx, by + 26, pctBuf, p.text2);
  } else {
    rd::fillRoundRect(bx, by, bw, 10, 5, p.surfSel);
    rd::fillRoundRect(bx, by, used > 10 ? used : 10, 10, 5, A());
    rd::text(FONT_SMALL, bx, by + 20, pctBuf, p.text2);
  }
  footer(nullptr, nullptr, true);
}

void loadFiles() {
  fileCount = storageList(filePath, files, MAX_FILES);
  fileSel = fileTop = 0;
}

void drawFiles() {
  const Pal &p = P();
  char sub[40];
  header(openItem->label, fit(fSmall(), filePath, W - 40, sub, sizeof sub));
  if (fileCount <= 0) {
    heroIcon(fileCount < 0 ? ICON_SD : ICON_FOLDER, 132, p.text3);
    const char *msg = fileCount < 0 ? (storageInfo().mounted ? "Can't open folder" : "No card mounted")
                                    : "Empty folder";
    rd::textCentered(classic() ? FONT_PX2 : FONT_TITLE, W / 2, 284, msg, p.text);
    footer(nullptr, nullptr, true);
    return;
  }
  keepVisible(fileSel, fileTop, fileCount);
  int end = fileTop + visibleRows();
  if (end > fileCount) end = fileCount;
  for (int i = fileTop; i < end; i++) {
    Row r;
    r.label = files[i].name;
    if (classic()) {
      static char dirName[52];
      if (files[i].dir) {
        snprintf(dirName, sizeof dirName, "%s/", files[i].name);
        r.label = dirName;
      }
    } else {
      r.icon = files[i].dir ? ICON_FOLDER : ICON_FILE;
    }
    if (files[i].dir) {
      r.trail = TR_CHEVRON;
    } else {
      char *b = valueBuf();
      formatBytes(files[i].size, b, 24);
      r.value = b;
    }
    drawRow(rowY(i - fileTop), r, i == fileSel);
  }
  scrollbar(fileTop, fileCount);
  footer(classic() ? "MOVE" : "move", files[fileSel].dir ? (classic() ? "OPEN" : "open") : nullptr, true);
}

void drawToast() {
  if (!toastMsg[0]) return;
  const uint32_t t = millis() - toastStart;
  if (t >= T_TOAST) return;
  // 0..1 slide-in, eased; mirrored on the way out.
  float k = t < T_SLIDE ? (float)t / T_SLIDE : (t > T_SLIDE + T_HOLD ? (float)(T_TOAST - t) / T_SLIDE : 1.f);
  k = 1.f - (1.f - k) * (1.f - k) * (1.f - k);
  const uint16_t fill = toastErr ? ERR_RED : A();
  const uint16_t ink = toastErr ? hex(0xFFFFFF) : onAccent();
  const AlphaMask *icon = toastIcon ? toastIcon : (toastErr ? ICON_ABOUT : ICON_CHECK);
  if (classic()) {
    // Full-width bar replacing V2's status bar, plus a 2 px edge.
    const int h = C_BAR_H + 6, y = (int)(-h + k * h);
    rd::fillRect(0, y, W, h, fill);
    rd::fillRect(0, y + h - 2, W, 2, P().bg);
    rd::mask(icon[I20], 10, y + (h - 2 - icon[I20].h) / 2, ink);
    char buf[48];
    rd::text(FONT_PX2, 38, y + (h - 2 - rd::lineHeight(FONT_PX2)) / 2 + 2,
             fit(FONT_PX2, toastMsg, W - 48, buf, sizeof buf), ink);
    return;
  }
  const int h = 44, x = 8, w = W - 16;
  const int y = (int)(-h - 4 + k * (h + 10));
  rd::fillRoundRect(x - 1, y - 1, w + 2, h + 2, 13, P().bg); // separation ring
  rd::fillRoundRect(x, y, w, h, 12, fill);
  rd::fillCircle(x + 24, y + h / 2.f, 15, ink, 40);
  rd::mask(icon[I20], x + 24 - icon[I20].w / 2, y + (h - icon[I20].h) / 2, ink);
  char buf[48];
  rd::text(FONT_LABEL, x + 48, y + (h - rd::lineHeight(FONT_LABEL)) / 2,
           fit(FONT_LABEL, toastMsg, w - 60, buf, sizeof buf), ink);
}

void render() {
  if (listMove.rowAt) {
    for (int i : {listMove.previous, listMove.next}) {
      const int y = rowY(i - listMove.top);
      rd::fillRect(0, y, W - 8, rowHeight(), P().bg);
      kit::Row row;
      listMove.rowAt(i, row);
      drawRow(y, row, i == listMove.next);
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
    case Screen::Files: drawFiles(); break;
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
    case ItemKind::Files:
      screen = Screen::Files;
      openItem = &it;
      snprintf(filePath, sizeof filePath, "/");
      loadFiles();
      return;
    case ItemKind::App:
      screen = Screen::App;
      openItem = &it;
      app = (const AppSpec *)it.ref;
      if (app->enter) app->enter();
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

void uiBegin() {
  depth = 0;
  stack[0] = {&MAIN_MENU, 0, 0};
  screen = Screen::Menu;
  updateHover();
  invalidate();
}

void uiToast(const char *msg, const AlphaMask *icon) {
  toastErr = msg[0] == '!';
  snprintf(toastMsg, sizeof toastMsg, "%s", msg + (toastErr ? 1 : 0));
  toastIcon = icon;
  toastStart = millis();
  invalidate();
}

void uiMove(int steps) {
  if (!steps) return;
  // If another input already moved the cursor this frame, redraw from the
  // final selection so neither previously selected row can be left behind.
  if (dirty) listMove.rowAt = nullptr;
  switch (screen) {
    case Screen::Menu: {
      Level &L = stack[depth];
      L.sel = constrain(L.sel + steps, 0, L.menu->count - 1);
      break;
    }
    case Screen::Option:
      pickSel = constrain(pickSel + steps, 0, opt()->count - 1);
      break;
    case Screen::Slider: {
      const SliderSpec *s = (const SliderSpec *)openItem->ref;
      s->set(constrain(s->get() + steps * s->step, s->min, 255));
      break;
    }
    case Screen::Files:
      if (fileCount > 0) fileSel = constrain(fileSel + steps, 0, fileCount - 1);
      break;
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
    case Screen::Files:
      if (fileCount > 0 && files[fileSel].dir) {
        size_t len = strlen(filePath);
        snprintf(filePath + len, sizeof filePath - len, "%s%s", len > 1 ? "/" : "", files[fileSel].name);
        loadFiles();
      }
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
      app = nullptr;
      screen = Screen::Menu;
    }
    updateHover();
    invalidate();
    return;
  }
  if (screen == Screen::Files && strcmp(filePath, "/") != 0) {
    char *slash = strrchr(filePath, '/');
    if (slash == filePath) filePath[1] = 0;
    else *slash = 0;
    loadFiles();
  } else if (screen != Screen::Menu) {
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
  if (toastMsg[0]) { // animate the banner; one last frame to clear it
    if (now - toastStart >= T_TOAST) toastMsg[0] = 0;
    else if (now - toastStart < T_SLIDE + 20 || now - toastStart > T_SLIDE + T_HOLD - 20) {
      // sliding: redraw every frame (hold phase needs no redraws)
    } else if (!dirty) {
      return;
    }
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
  Serial.printf("ui: render + flush %lu us\n", (unsigned long)(micros() - t0));
}

void uiTimeFrames() { framesToTime = 20; }

void uiInvalidate() { invalidate(); }

void uiBusy(const char *msg) {
  const Pal &p = P();
  const int w = W - 64, h = 120, x = 32, y = (rd::H - h) / 2;
  if (classic()) {
    rd::fillRect(x, y, w, h, p.bg);
    rd::strokeRoundRect(x, y, w, h, 2, 1, INK());
    rd::textCentered(FONT_PX2, W / 2, y + 36, msg, p.text);
    rd::textCentered(FONT_PX2, W / 2, y + 70, "PLEASE WAIT", p.text2);
  } else {
    rd::fillRoundRect(x - 2, y - 2, w + 4, h + 4, 18, p.border);
    rd::fillRoundRect(x, y, w, h, 16, p.surf);
    rd::mask(ICON_SD[I40], W / 2 - ICON_SD[I40].w / 2, y + 16, INK());
    rd::textCentered(FONT_LABEL, W / 2, y + 66, msg, p.text);
    rd::textCentered(FONT_SMALL, W / 2, y + 92, "Don't remove the card", p.text2);
  }
  rd::flush();
  invalidate();
}

void uiStorageChanged() {
  if (screen == Screen::Files) {
    snprintf(filePath, sizeof filePath, "/");
    loadFiles();
  }
  uiToast(storageInfo().mounted ? "SD card mounted" : "!SD card removed", ICON_SD);
}

void uiAppRedraw() { invalidate(); }

bool uiKeepAwake() { return screen == Screen::App && app && app->keepAwake && app->keepAwake(); }

// ------------------------------------------------------------ kit (public)
namespace kit {
const Pal &pal() { return P(); }
bool classic() { return ::classic(); }
uint16_t accent() { return A(); }
uint16_t ink() { return INK(); }
uint16_t onAcc() { return onAccent(); }
void header(const char *title, const char *sub) { ::header(title, sub); }
void footer(const char *turn, const char *press, bool back) { ::footer(turn, press, back); }
void row(int y, const Row &r, bool sel) { drawRow(y, r, sel); }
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
    drawRow(::rowY(i - top), r, i == sel);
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
int infoTable(int y0, const char *const *k, char (*v)[28], int n, int accentRow) {
  ::infoTable(y0, k, v, n, accentRow);
  return ::classic() ? y0 + n * 34 : y0 + n * 34 + 8;
}
void message(const AlphaMask *icon, const char *title, const char *line, uint16_t tint) {
  ::heroIcon(icon, 132, tint);
  rd::textCentered(::classic() ? FONT_PX2 : FONT_TITLE, W / 2, 284, title, P().text);
  if (line) rd::textCentered(::fSmall(), W / 2, 318, line, P().text2);
}
void signalBars(int x, int y, int h, int bars, uint16_t on, uint16_t off) { signalBarsAt(x, y, h, bars, on, off); }
int contentTop() { return ::classic() ? 92 : 104; }
int contentBottom() { return ::classic() ? C_FOOT_Y - 6 : 440; }
const AAFont &fBody() { return ::classic() ? FONT_PX2 : FONT_LABEL; }
const AAFont &fSmall() { return ::fSmall(); }
const AAFont &fBig() { return ::classic() ? FONT_PX3 : FONT_BIG; }
const char *fit(const AAFont &f, const char *s, int maxW, char *buf, int n) { return ::fit(f, s, maxW, buf, n); }
} // namespace kit
