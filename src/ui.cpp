// Project Skull Breaker v3 — menu UI engine. See include/ui.h.

#include "ui.h"

namespace {

// ---- Look ----
constexpr uint16_t COL_BG     = 0x0000; // black
constexpr uint16_t COL_FG     = 0xFFFF; // white
constexpr uint16_t COL_DIM    = 0x8410; // gray
constexpr uint16_t COL_BAR    = 0x2104; // dark gray (status bar / footer)
constexpr uint16_t COL_ACCENT = 0xC000; // dark red (selection, bars)
constexpr uint16_t COL_OK     = 0x07E0; // green
constexpr uint16_t COL_BAD    = 0xF800; // red

// ---- Layout (320x480 portrait) ----
constexpr int SCREEN_W = 320;
constexpr int SCREEN_H = 480;
constexpr int BAR_H = 32;   // top status bar
constexpr int FOOT_H = 24;  // bottom hint bar
constexpr int ROW_H = 44;
constexpr int LIST_Y = BAR_H + 6;
constexpr int VISIBLE_ROWS = (SCREEN_H - LIST_Y - FOOT_H) / ROW_H; // 9
constexpr int CHAR_W2 = 12; // text size 2 glyph width

constexpr int MAX_DEPTH = 8;
constexpr int BRIGHTNESS_STEP = 8;

enum class Screen : uint8_t { List, Placeholder, Brightness };

Arduino_GFX *g = nullptr;
const Menu *stack[MAX_DEPTH];
uint8_t sel[MAX_DEPTH]; // highlighted item per level (kept when going back)
uint8_t top[MAX_DEPTH]; // first visible item per level (scrolling)
int depth = 0;
Screen screen = Screen::List;
const MenuItem *openItem = nullptr;
bool sdOk = false;

const Menu *cur() { return stack[depth]; }

void drawStatusBar(const char *title) {
  g->fillRect(0, 0, SCREEN_W, BAR_H, COL_BAR);
  g->setTextSize(2);
  g->setTextColor(COL_FG);
  g->setCursor(8, 8);
  g->print(title);
  g->setTextColor(sdOk ? COL_OK : COL_BAD);
  g->setCursor(SCREEN_W - 8 - 2 * CHAR_W2, 8);
  g->print("SD");
}

void drawFooter(const char *hint) {
  g->fillRect(0, SCREEN_H - FOOT_H, SCREEN_W, FOOT_H, COL_BAR);
  g->setTextSize(1);
  g->setTextColor(COL_DIM);
  g->setCursor(8, SCREEN_H - FOOT_H + 8);
  g->print(hint);
}

void drawRow(int index) {
  int row = index - top[depth];
  if (row < 0 || row >= VISIBLE_ROWS) return;
  int y = LIST_Y + row * ROW_H;
  bool selected = (index == sel[depth]);
  g->fillRect(0, y, SCREEN_W, ROW_H - 4, selected ? COL_ACCENT : COL_BG);

  const MenuItem &it = cur()->items[index];
  g->setTextSize(2);
  g->setTextColor(COL_FG);
  g->setCursor(16, y + 12);
  g->print(it.label);
  if (it.kind == ItemKind::Submenu) {
    g->setCursor(SCREEN_W - 16 - CHAR_W2, y + 12);
    g->print(">");
  }
}

void drawScrollHints() {
  // Small arrows on the right edge when there are more items off-screen.
  int x = SCREEN_W - 10;
  g->fillRect(x - 6, LIST_Y, 12, 8, COL_BG);
  g->fillRect(x - 6, SCREEN_H - FOOT_H - 10, 12, 8, COL_BG);
  if (top[depth] > 0)
    g->fillTriangle(x, LIST_Y, x - 5, LIST_Y + 6, x + 5, LIST_Y + 6, COL_DIM);
  if (top[depth] + VISIBLE_ROWS < cur()->count) {
    int y = SCREEN_H - FOOT_H - 4;
    g->fillTriangle(x, y, x - 5, y - 6, x + 5, y - 6, COL_DIM);
  }
}

void drawList() {
  g->fillScreen(COL_BG);
  drawStatusBar(cur()->title);
  int end = top[depth] + VISIBLE_ROWS;
  if (end > cur()->count) end = cur()->count;
  for (int i = top[depth]; i < end; i++) drawRow(i);
  drawScrollHints();
  drawFooter(depth > 0 ? "turn: move   press: open   hold: back"
                       : "turn: move   press: open");
}

void moveSelection(int dir) {
  int n = cur()->count;
  if (n == 0) return;
  int old = sel[depth];
  int now = old + dir;
  if (now < 0) now = 0;
  if (now >= n) now = n - 1;
  if (now == old) return;
  sel[depth] = now;

  // Scrolled past the visible window: redraw the whole list.
  if (now < top[depth]) {
    top[depth] = now;
    drawList();
    return;
  }
  if (now >= top[depth] + VISIBLE_ROWS) {
    top[depth] = now - VISIBLE_ROWS + 1;
    drawList();
    return;
  }
  // Otherwise only repaint the two rows that changed (no flicker).
  drawRow(old);
  drawRow(now);
}

void drawPlaceholder() {
  g->fillScreen(COL_BG);
  drawStatusBar(openItem->label);
  g->setTextSize(2);
  g->setTextColor(COL_DIM);
  g->setCursor(16, LIST_Y + 40);
  g->print("Not built yet.");
  drawFooter("press or hold: back");
}

void drawBrightnessValue() {
  int v = getBrightness();
  int pct = (v * 100 + 127) / 255;
  g->fillRect(0, 180, SCREEN_W, 120, COL_BG);

  char buf[8];
  snprintf(buf, sizeof buf, "%d%%", pct);
  g->setTextSize(5);
  g->setTextColor(COL_FG);
  g->setCursor((SCREEN_W - (int)strlen(buf) * 30) / 2, 190);
  g->print(buf);

  const int bx = 20, by = 260, bw = SCREEN_W - 40, bh = 24;
  g->drawRect(bx, by, bw, bh, COL_FG);
  g->fillRect(bx + 2, by + 2, (bw - 4) * v / 255, bh - 4, COL_ACCENT);
}

void drawBrightnessScreen() {
  g->fillScreen(COL_BG);
  drawStatusBar(openItem->label);
  drawBrightnessValue();
  drawFooter("turn: adjust   press or hold: back");
}

void openSelected() {
  const MenuItem &it = cur()->items[sel[depth]];
  switch (it.kind) {
    case ItemKind::Submenu:
      if (!it.submenu || depth + 1 >= MAX_DEPTH) return;
      depth++;
      stack[depth] = it.submenu;
      sel[depth] = 0;
      top[depth] = 0;
      drawList();
      break;
    case ItemKind::Placeholder:
      openItem = &it;
      screen = Screen::Placeholder;
      drawPlaceholder();
      break;
    case ItemKind::Brightness:
      openItem = &it;
      screen = Screen::Brightness;
      drawBrightnessScreen();
      break;
  }
}

void backToList() {
  screen = Screen::List;
  drawList();
}

void goBack() {
  if (depth == 0) return;
  depth--;
  drawList();
}

} // namespace

void uiSetSdStatus(bool mounted) { sdOk = mounted; }

void uiBegin(Arduino_GFX *gfx) {
  g = gfx;
  depth = 0;
  stack[0] = &MAIN_MENU;
  sel[0] = 0;
  top[0] = 0;
  screen = Screen::List;
  drawList();
}

void uiHandle(InputEvent ev) {
  if (!g || ev == InputEvent::None) return;

  switch (screen) {
    case Screen::List:
      if (ev == InputEvent::Next) moveSelection(+1);
      else if (ev == InputEvent::Prev) moveSelection(-1);
      else if (ev == InputEvent::Select) openSelected();
      else if (ev == InputEvent::Back) goBack();
      break;

    case Screen::Placeholder:
      if (ev == InputEvent::Select || ev == InputEvent::Back) backToList();
      break;

    case Screen::Brightness:
      if (ev == InputEvent::Next) {
        setBrightness(getBrightness() + BRIGHTNESS_STEP);
        drawBrightnessValue();
      } else if (ev == InputEvent::Prev) {
        setBrightness(getBrightness() - BRIGHTNESS_STEP);
        drawBrightnessValue();
      } else {
        backToList();
      }
      break;
  }
}
