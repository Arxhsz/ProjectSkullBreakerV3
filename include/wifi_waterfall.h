#pragma once
#include <stdint.h>

constexpr int WATERFALL_WIDTH = 216;
constexpr int WATERFALL_ROWS = 128;

struct WaterfallHistory {
  uint8_t (*rows)[WATERFALL_WIDTH];
  int head;  // next row to write
  int count;
};

struct WaterfallAxis { int x, y, width; };
WaterfallAxis drawWaterfall(const WaterfallHistory &history, int y, int height,
                           const char *title, const char *emptyText);
void drawWifiWaterfall(int y, int height);
