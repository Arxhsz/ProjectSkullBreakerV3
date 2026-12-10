// Project Skull Breaker v3 — menu UI. See include/ui.h.
//
// Every change marks the UI dirty; uiTick() redraws the whole screen into
// the PSRAM framebuffer and rd::flush() sends only the pixels that changed.

#include "ui.h"
#include <Arduino.h>
#include "render.h"
#include "settings.h"

namespace {
using rd::hex;
using rd::W;

// ---- Modern palette (near-black base, theme accent on top) ----
constexpr uint16_t BG = hex(0x0A0B0D);
constexpr uint16_t SURF = hex(0x15171B);
constexpr uint16_t SURF2 = hex(0x1F2228);
constexpr uint16_t BORDER = hex(0x272B32);
constexpr uint16_t TEXT = hex(0xE8EAED);
constexpr uint16_t TEXT2 = hex(0x8B919A);
constexpr uint16_t TEXT3 = hex(0x545A63);

// ---- Classic V2 palette (V2's greys, theme accent instead of white) ----
constexpr uint16_t CL_BAR = hex(0x323232);
constexpr uint16_t CL_BARLINE = hex(0x505050);
constexpr uint16_t CL_TILE = hex(0x121212);
constexpr uint16_t CL_SEL = hex(0x222222);
constexpr uint16_t CL_BORDER = hex(0x343434);
constexpr uint16_t CL_DIV = hex(0x404040);
constexpr uint16_t CL_SOFT = hex(0xA0A0A0);
constexpr uint16_t CL_DIM = hex(0x828282);
constexpr uint16_t CL_TEXT = hex(0xFFFFFF);

enum IconSize { I20 = 0, I24 = 1, I40 = 2, I72 = 3 };

// ---- Geometry ----
constexpr int M_LIST_Y = 108, M_ROW_H = 58, M_ROW_PITCH = 66, M_VISIBLE = 5;
constexpr int M_X = 12, M_W = W - 24;
constexpr int C_LIST_Y = 102, C_ROW_H = 40, C_ROW_PITCH = 50, C_VISIBLE = 6;
constexpr int C_TILE_W = 145, C_TILE_H = 96, C_TILE_GAP = 10, C_TILE_Y = 104;

constexpr int MAX_DEPTH = 6;
constexpr int BRIGHT_STEP = 8;

struct Level {
  const Menu *menu;
  int sel, top;
};
Level stack[MAX_DEPTH];
int depth = 0;

enum class Screen : uint8_t { Menu, Placeholder, Brightness, Picker, About };
Screen screen = Screen::Menu;
const MenuItem *openItem = nullptr;
int pickSel = 0, pickTop = 0;
bool dirty = true;
bool sdOk = false;
char sdDesc[32] = "not mounted";

bool classic() { return settings.layout == LAYOUT_CLASSIC; }
uint16_t A() { return accent565(); }
uint16_t textMain() { return classic() ? CL_TEXT : TEXT; }
uint16_t textSoft() { return classic() ? CL_SOFT : TEXT2; }
int visibleRows() { return classic() ? C_VISIBLE : M_VISIBLE; }
int rowY(int k) { return classic() ? C_LIST_Y + k * C_ROW_PITCH : M_LIST_Y + k * M_ROW_PITCH; }

void keepVisible(int sel, int &top, int count) {
  int vis = visibleRows();
  if (sel < top) top = sel;
  if (sel >= top + vis) top = sel - vis + 1;
  if (top > count - vis) top = count - vis;
  if (top < 0) top = 0;
}

// ------------------------------------------------------------ row model
enum Trail : uint8_t { TR_NONE, TR_CHEVRON, TR_CHECK };
struct Row {
  const AlphaMask *icon = nullptr;
  int swatch = -1; // theme index drawn as a color dot instead of an icon
  const char *label = "";
  const char *sub = nullptr;
  const char *value = nullptr;
  int valueSwatch = -1;
  Trail trail = TR_NONE;
};

Row rowForItem(const MenuItem &it) {
  static char valueBuf[MAX_DEPTH][16];
  static int slot = 0;
  Row r;
  r.icon = it.icon;
  r.label = it.label;
  r.sub = it.subtitle;
  r.trail = TR_CHEVRON;
  switch (it.kind) {
    case ItemKind::Brightness: {
      char *b = valueBuf[slot++ % MAX_DEPTH];
      snprintf(b, 16, "%d%%", (getBrightness() * 100 + 127) / 255);
      r.value = b;
      break;
    }
    case ItemKind::ThemePicker:
      r.value = THEMES[settings.theme].name;
      r.valueSwatch = settings.theme;
      break;
    case ItemKind::LayoutPicker:
      r.value = LAYOUT_NAMES[settings.layout];
      break;
    default:
      break;
  }
  return r;
}

void swatch(float cx, float cy, float r, int theme, uint16_t ringBg) {
  rd::fillCircle(cx, cy, r + 2, ringBg);
  rd::fillCircle(cx, cy, r, hex(THEMES[theme].rgb));
}

// ------------------------------------------------------- chrome: bars
void statusBar(const char *title) {
  if (classic()) {
    rd::fillRect(0, 0, W, 26, CL_BAR);
    rd::fillRect(0, 26, W, 1, CL_BARLINE);
    rd::mask(ICON_SD[I20], 8, 3, sdOk ? CL_TEXT : CL_DIM);
    rd::textCentered(FONT_SMALL, W / 2, 6, title, CL_TEXT);
    rd::mask(LOGO_SMALL, W - LOGO_SMALL.w - 8, 2, A());
  } else {
    rd::mask(LOGO_SMALL, 14, 8, A());
    rd::text(FONT_SMALL, 14 + LOGO_SMALL.w + 10, 12, "SKULL BREAKER", TEXT2, 1);
    rd::mask(ICON_SD[I20], W - 34, 9, sdOk ? A() : TEXT3);
  }
}

void header(const char *title, const char *sub) {
  if (classic()) {
    rd::text(FONT_TITLE, 20, 36, title, CL_TEXT);
    if (sub) rd::text(FONT_SMALL, 20, 66, sub, CL_SOFT);
    rd::fillRect(12, 90, W - 24, 1, CL_BORDER);
  } else {
    rd::text(FONT_TITLE, 16, 46, title, TEXT);
    if (sub) rd::text(FONT_SMALL, 16, 78, sub, TEXT2);
  }
}

// turn/press labels may be nullptr; back = show the BOOT hint
void footer(const char *turn, const char *press, bool back) {
  if (classic()) {
    rd::fillRect(12, 444, W - 24, 1, CL_BORDER);
    char left[24] = "";
    if (press) snprintf(left, sizeof left, "SEL %s", press);
    else if (turn) snprintf(left, sizeof left, "TURN %s", turn);
    rd::text(FONT_SMALL, 16, 454, left, CL_SOFT);
    if (back) rd::textRight(FONT_SMALL, W - 16, 454, "BOOT back", CL_SOFT);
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
    x = rd::text(FONT_SMALL, x, 452, keys[i], A(), 1) + 5;
    x = rd::text(FONT_SMALL, x, 452, labels[i], TEXT3) + 18;
  }
}

// ------------------------------------------------------------- rows
void rowModern(int y, const Row &r, bool sel) {
  const int h = M_ROW_H;
  const uint16_t a = A();
  const uint16_t fg = sel ? BG : TEXT;
  const uint16_t fg2 = sel ? rd::blend(BG, a, 165) : TEXT2;
  rd::fillRoundRect(M_X, y, M_W, h, 14, sel ? a : SURF);

  int tx = M_X + 18;
  if (r.icon || r.swatch >= 0) {
    const int bx = M_X + 9, by = y + (h - 40) / 2;
    rd::fillRoundRect(bx, by, 40, 40, 11, sel ? rd::blend(BG, a, 48) : rd::blend(a, SURF, 26));
    if (r.icon) rd::mask(r.icon[I24], bx + 8, by + 8, sel ? BG : a);
    else swatch(bx + 20, by + 20, 11, r.swatch, sel ? BG : SURF);
    tx = bx + 40 + 13;
  }

  int right = M_X + M_W - 14;
  if (r.trail == TR_CHEVRON) {
    rd::mask(ICON_CHEVRON[I20], right - 14, y + (h - 20) / 2, sel ? BG : TEXT3);
    right -= 24;
  } else if (r.trail == TR_CHECK) {
    rd::mask(ICON_CHECK[I24], right - 22, y + (h - 24) / 2, sel ? BG : a);
    right -= 32;
  }
  if (r.value) {
    int vx = right - rd::textWidth(FONT_SMALL, r.value);
    rd::text(FONT_SMALL, vx, y + (h - rd::lineHeight(FONT_SMALL)) / 2, r.value, fg2);
    if (r.valueSwatch >= 0) swatch(vx - 11, y + h / 2.f, 5, r.valueSwatch, sel ? a : SURF);
  }

  if (r.sub) {
    rd::text(FONT_LABEL, tx, y + 10, r.label, fg);
    rd::text(FONT_SMALL, tx, y + 33, r.sub, fg2);
  } else {
    rd::text(FONT_LABEL, tx, y + (h - rd::lineHeight(FONT_LABEL)) / 2, r.label, fg);
  }
}

void rowClassic(int y, const Row &r, bool sel) {
  const int x = 10, w = W - 20, h = C_ROW_H;
  rd::fillRoundRect(x, y, w, h, 6, sel ? CL_SEL : CL_TILE);
  rd::strokeRoundRect(x, y, w, h, 6, 1, sel ? A() : CL_BORDER);
  const uint16_t fg = sel ? A() : CL_TEXT;
  if (r.icon) rd::mask(r.icon[I20], 22, y + 10, fg);
  else if (r.swatch >= 0) swatch(32, y + 20, 7, r.swatch, sel ? CL_SEL : CL_TILE);
  rd::fillRect(54, y + 10, 1, 20, hex(0x464646));
  rd::text(FONT_LABEL, 66, y + (h - rd::lineHeight(FONT_LABEL)) / 2, r.label, fg);

  int right = x + w - 12;
  if (r.trail == TR_CHECK) {
    rd::mask(ICON_CHECK[I20], right - 20, y + 10, A());
    right -= 28;
  }
  if (r.value) {
    int vx = right - rd::textWidth(FONT_SMALL, r.value);
    rd::text(FONT_SMALL, vx, y + (h - rd::lineHeight(FONT_SMALL)) / 2, r.value, CL_SOFT);
    if (r.valueSwatch >= 0) swatch(vx - 10, y + h / 2.f, 4, r.valueSwatch, sel ? CL_SEL : CL_TILE);
  }
}

void drawRow(int y, const Row &r, bool sel) {
  if (classic()) rowClassic(y, r, sel);
  else rowModern(y, r, sel);
}

void scrollbar(int top, int count) {
  int vis = visibleRows();
  if (count <= vis || classic()) return;
  int y0 = rowY(0), h = rowY(vis - 1) + M_ROW_H - y0;
  rd::fillRoundRect(W - 6, y0, 3, h, 1, SURF2);
  int th = h * vis / count, ty = y0 + (h - th) * top / (count - vis);
  rd::fillRoundRect(W - 6, ty, 3, th, 1, A());
}

void tileClassic(int i, const MenuItem &it, bool sel) {
  const int x = 10 + (i % 2) * (C_TILE_W + C_TILE_GAP);
  const int y = C_TILE_Y + (i / 2) * (C_TILE_H + C_TILE_GAP);
  if (sel) rd::strokeRoundRect(x - 3, y - 3, C_TILE_W + 6, C_TILE_H + 6, 10, 2, A());
  rd::fillRoundRect(x, y, C_TILE_W, C_TILE_H, 8, sel ? CL_SEL : CL_TILE);
  rd::strokeRoundRect(x, y, C_TILE_W, C_TILE_H, 8, 1, sel ? A() : CL_BORDER);
  if (it.icon) rd::mask(it.icon[I40], x + (C_TILE_W - 40) / 2, y + 12, sel ? A() : CL_TEXT);
  rd::fillRect(x + 16, y + 62, C_TILE_W - 32, 1, CL_DIV);
  rd::textCentered(FONT_LABEL, x + C_TILE_W / 2, y + 68, it.label, sel ? A() : CL_TEXT);
}

// ------------------------------------------------------------ screens
void drawMenu() {
  Level &L = stack[depth];
  const Menu *m = L.menu;
  header(m->title, m->subtitle);
  if (classic() && depth == 0 && m->count <= 6) {
    for (int i = 0; i < m->count; i++) tileClassic(i, m->items[i], i == L.sel);
  } else {
    keepVisible(L.sel, L.top, m->count);
    int end = L.top + visibleRows();
    if (end > m->count) end = m->count;
    for (int i = L.top; i < end; i++) drawRow(rowY(i - L.top), rowForItem(m->items[i]), i == L.sel);
    scrollbar(L.top, m->count);
  }
  footer("move", "select", depth > 0);
}

void drawPlaceholder() {
  header(openItem->label, openItem->subtitle);
  const int cx = W / 2, box = 120, by = 132;
  if (classic()) {
    rd::fillRoundRect(cx - box / 2, by, box, box, 10, CL_TILE);
    rd::strokeRoundRect(cx - box / 2, by, box, box, 10, 1, CL_BORDER);
  } else {
    rd::fillRoundRect(cx - box / 2, by, box, box, 30, rd::blend(A(), BG, 26));
  }
  if (openItem->icon) rd::mask(openItem->icon[I72], cx - 36, by + 24, A());
  rd::textCentered(FONT_TITLE, cx, by + box + 34, "Not built yet", textMain());
  rd::textCentered(FONT_SMALL, cx, by + box + 68, "This module is a placeholder.", textSoft());
  footer(nullptr, nullptr, true);
}

void drawBrightness() {
  header(openItem->label, "Screen and onboard LED");
  const int b = getBrightness();
  char buf[8];
  snprintf(buf, sizeof buf, "%d%%", (b * 100 + 127) / 255);
  rd::textCentered(FONT_BIG, W / 2, 150, buf, textMain());

  const int tx = 34, tw = W - 68, ty = 252, th = 10;
  rd::fillRoundRect(tx, ty, tw, th, 5, classic() ? CL_SEL : SURF2);
  const int fw = th + (tw - th) * b / 255;
  rd::fillRoundRect(tx, ty, fw, th, 5, A());
  const float kx = tx + fw - th / 2.f, ky = ty + th / 2.f;
  rd::fillCircle(kx, ky, 13, BG);
  rd::fillCircle(kx, ky, 10, A());
  rd::textCentered(FONT_SMALL, W / 2, 292, "Turn the knob to adjust", textSoft());
  footer("adjust", nullptr, true);
}

bool pickingTheme() { return openItem->kind == ItemKind::ThemePicker; }
int pickerCount() { return pickingTheme() ? THEME_COUNT : LAYOUT_COUNT; }
int pickerCurrent() { return pickingTheme() ? settings.theme : settings.layout; }

Row pickerRow(int i) {
  static char hexBuf[THEME_COUNT][8];
  Row r;
  if (pickingTheme()) {
    snprintf(hexBuf[i], 8, "#%06lX", (unsigned long)THEMES[i].rgb);
    r.swatch = i;
    r.label = THEMES[i].name;
    r.sub = hexBuf[i];
  } else {
    r.icon = ICON_LAYOUT;
    r.label = LAYOUT_NAMES[i];
    r.sub = (i == LAYOUT_MODERN) ? "Cards with icons" : "Tile grid, V2 style";
  }
  r.trail = (i == pickerCurrent()) ? TR_CHECK : TR_NONE;
  return r;
}

void drawPicker() {
  header(openItem->label, "Press to apply. Saved automatically.");
  const int n = pickerCount();
  keepVisible(pickSel, pickTop, n);
  int end = pickTop + visibleRows();
  if (end > n) end = n;
  for (int i = pickTop; i < end; i++) drawRow(rowY(i - pickTop), pickerRow(i), i == pickSel);
  scrollbar(pickTop, n);
  footer("move", "apply", true);
}

void drawAbout() {
  header(openItem->label, "Project Skull Breaker v3");
  char v[8][28];
  const char *k[8] = {"Firmware", "Built", "Board", "PSRAM", "Display", "SD card", "Theme", "Layout"};
  snprintf(v[0], 28, "v3.0-dev");
  snprintf(v[1], 28, "%s", __DATE__);
  snprintf(v[2], 28, "ESP32-S3 N16R8");
  snprintf(v[3], 28, "%u MB", (unsigned)(ESP.getPsramSize() >> 20));
  snprintf(v[4], 28, "ST7796 320x480");
  snprintf(v[5], 28, "%s", sdDesc);
  snprintf(v[6], 28, "%s", THEMES[settings.theme].name);
  snprintf(v[7], 28, "%s", LAYOUT_NAMES[settings.layout]);

  const int px = classic() ? 10 : 12, pw = W - 2 * px, py = classic() ? 102 : 106;
  const int rowH = 36, ph = 8 * rowH + 8;
  if (classic()) {
    rd::fillRoundRect(px, py, pw, ph, 6, CL_TILE);
    rd::strokeRoundRect(px, py, pw, ph, 6, 1, CL_BORDER);
  } else {
    rd::fillRoundRect(px, py, pw, ph, 14, SURF);
  }
  for (int i = 0; i < 8; i++) {
    int y = py + 4 + i * rowH;
    rd::text(FONT_SMALL, px + 16, y + 10, k[i], textSoft());
    rd::textRight(FONT_MONO, px + pw - 16, y + 11, v[i], i == 0 ? A() : textMain());
    if (i < 7) rd::fillRect(px + 16, y + rowH, pw - 32, 1, classic() ? CL_BORDER : BORDER);
  }
  footer(nullptr, nullptr, true);
}

void render() {
  rd::clear(BG);
  statusBar(screen == Screen::Menu ? stack[depth].menu->title : openItem->label);
  switch (screen) {
    case Screen::Menu: drawMenu(); break;
    case Screen::Placeholder: drawPlaceholder(); break;
    case Screen::Brightness: drawBrightness(); break;
    case Screen::Picker: drawPicker(); break;
    case Screen::About: drawAbout(); break;
  }
  rd::flush();
}

void openItemAt(const MenuItem &it) {
  switch (it.kind) {
    case ItemKind::Submenu:
      if (it.submenu && depth + 1 < MAX_DEPTH) {
        depth++;
        stack[depth] = {it.submenu, 0, 0};
      }
      return;
    case ItemKind::Placeholder: screen = Screen::Placeholder; break;
    case ItemKind::Brightness: screen = Screen::Brightness; break;
    case ItemKind::About: screen = Screen::About; break;
    case ItemKind::ThemePicker:
    case ItemKind::LayoutPicker:
      screen = Screen::Picker;
      openItem = &it;
      pickSel = pickerCurrent();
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
  dirty = true;
}

void uiSetSdInfo(bool mounted, const char *desc) {
  sdOk = mounted;
  snprintf(sdDesc, sizeof sdDesc, "%s", desc);
  dirty = true;
}

void uiMove(int steps) {
  if (!steps) return;
  switch (screen) {
    case Screen::Menu: {
      Level &L = stack[depth];
      L.sel = constrain(L.sel + steps, 0, L.menu->count - 1);
      break;
    }
    case Screen::Picker:
      pickSel = constrain(pickSel + steps, 0, pickerCount() - 1);
      break;
    case Screen::Brightness:
      setBrightness(getBrightness() + steps * BRIGHT_STEP);
      break;
    default:
      return;
  }
  dirty = true;
}

void uiSelect() {
  switch (screen) {
    case Screen::Menu: {
      Level &L = stack[depth];
      openItemAt(L.menu->items[L.sel]);
      break;
    }
    case Screen::Picker:
      if (pickingTheme()) {
        settings.theme = pickSel;
        ledRefresh();
      } else {
        settings.layout = pickSel;
      }
      settingsSave();
      break;
    case Screen::Brightness:
      settingsSave();
      screen = Screen::Menu;
      break;
    default:
      return;
  }
  dirty = true;
}

void uiBack() {
  if (screen != Screen::Menu) {
    if (screen == Screen::Brightness) settingsSave();
    screen = Screen::Menu;
  } else if (depth > 0) {
    depth--;
  } else {
    return;
  }
  dirty = true;
}

void uiTick() {
  if (!dirty) return;
  dirty = false;
  render();
}

void uiInvalidate() { dirty = true; }
