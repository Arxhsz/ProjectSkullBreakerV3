// Project Skull Breaker v3 — drawing kit for feature apps.
//
// Feature screens (WiFi scanner, ...) are AppSpecs (see ui.h). They draw
// with these helpers so they match both modern layouts and display modes.
//
// Screen frame: the status bar is already drawn; call kit::header() first
// and kit::footer() last. Content goes between kit::contentTop() and
// kit::contentBottom().
#pragma once
#include <stdint.h>
#include "gen/assets.h"
#include "render.h"

namespace kit {

struct Pal {
  uint16_t bg, surf, surfSel, border, line, text, label, text2, text3, bar;
};
const Pal &pal();
uint16_t accent(); // theme accent (fills, bars)
uint16_t ink();    // accent darkened for text/icons on light backgrounds

enum Trail : uint8_t { TR_NONE, TR_CHEVRON, TR_CHECK, TR_BOX, TR_BOX_CHECK };

// One list row. Unset fields are simply not drawn.
struct Row {
  const AlphaMask *icon = nullptr; // 3-size icon set (ICON_xxx)
  int32_t swatch = -1;             // 0xRRGGBB color dot instead of an icon
  int8_t bars = -1;                // 0..4 signal bars instead of an icon
  const char *label = "";
  const char *sub = nullptr;       // second line
  const char *subValue = nullptr;  // right-aligned facts alongside the second line
  const char *value = nullptr;     // right-aligned (or 2nd line if sub set)
  int32_t valueSwatch = -1;
  int toggle = -1;                 // -1 none, 0 off, 1 on
  Trail trail = TR_NONE;
  uint8_t number = 0;              // optional numbered list row
};

void header(const char *title, const char *sub);
// Hints: turn/press labels (nullptr = hide), back = show the BOOT hint.
void footer(const char *turn, const char *press, bool back);
void row(int y, const Row &r, bool sel);
int rowY(int k);       // y of visible row k
int rowHeight();
int visibleRows();
void keepVisible(int sel, int &top, int count);
void scrollbar(int top, int count);
// Draws a scrolling list of `count` rows; rowAt(i, row) fills row i.
void list(int sel, int &top, int count, void (*rowAt)(int i, Row &r));
void moveList(int steps, int &sel, int top, int count, void (*rowAt)(int i, Row &r));
void heroIcon(const AlphaMask *icon, int by, uint16_t tint); // icon: 3-size set
// Label/value card. Returns bottom y.
int infoTable(int y0, const char *const *keys, const char *const *vals, int n, int accentRow);
template <int N>
int infoTable(int y0, const char *const *keys, char (&vals)[N][28], int n, int accentRow) {
  const char *values[N];
  for (int i = 0; i < n; ++i) values[i] = vals[i];
  return infoTable(y0, keys, values, n, accentRow);
}
// Empty / busy state: big icon + title + one line.
void message(const AlphaMask *icon, const char *title, const char *line, uint16_t tint);
void signalBars(int x, int y, int h, int bars, uint16_t on, uint16_t off); // 4 bars, width ~h

int contentTop();    // first y under the header
int contentBottom(); // last y above the footer

const AAFont &fBody();  // menu text
const AAFont &fSmall(); // secondary text
const AAFont &fBig();   // large numbers
// Copies s into buf, shortened with "..." to fit maxW pixels.
const char *fit(const AAFont &f, const char *s, int maxW, char *buf, int n);

} // namespace kit
