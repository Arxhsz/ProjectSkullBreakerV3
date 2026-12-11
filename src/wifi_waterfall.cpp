#include "wifi_waterfall.h"
#include <Arduino.h>
#include "render.h"
#include "ui_kit.h"
#include "wifi_sniff.h"

using rd::W;

namespace {
using rd::hex;

// Palette stops and bilinear history sampling from V2's WiFi waterfall
// (MainMenu.cpp, d537fe3), adapted to this framebuffer.
uint16_t waterfallColor(int level) {
  struct Stop { int level, r, g, b; };
  static constexpr Stop stops[] = {
      {7, 0, 0, 0}, {24, 0, 3, 16}, {48, 0, 12, 52}, {76, 0, 42, 135},
      {104, 0, 125, 225}, {132, 0, 225, 235}, {160, 42, 215, 130},
      {190, 188, 220, 48}, {218, 255, 174, 30}, {242, 255, 62, 82},
      {255, 255, 255, 255}};
  if (level < stops[0].level) return 0;
  for (unsigned i = 1; i < sizeof stops / sizeof stops[0]; ++i) {
    const Stop &lo = stops[i - 1], &hi = stops[i];
    if (level > hi.level) continue;
    auto mix = [&](int a, int b) { return a + (b - a) * (level - lo.level) / (hi.level - lo.level); };
    return hex((mix(lo.r, hi.r) << 16) | (mix(lo.g, hi.g) << 8) | mix(lo.b, hi.b));
  }
  return hex(0xFFFFFF);
}

} // namespace

WaterfallAxis drawWaterfall(const WaterfallHistory &history, int y, int height,
                           const char *title, const char *emptyText) {
  const kit::Pal &p = kit::pal();
  constexpr int x = 12, w = W - x * 2;
  const int plotH = height - 54;
  constexpr int plotX = x + 11, plotW = w - 22;
  const int plotY = y + 33;
  rd::fillRoundRect(x, y, w, height, 8, p.surf);
  rd::strokeRoundRect(x, y, w, height, 8, 1, p.border);
  rd::text(kit::fBody(), plotX, y + 7, title, p.text);
  rd::textRight(FONT_MONO, x + w - 11, y + 10, "NEWEST FIRST", p.text2);
  rd::fillRect(plotX, plotY, plotW, plotH, 0);
  if (!history.count) {
    rd::textCentered(FONT_MONO, W / 2, plotY + (plotH - rd::lineHeight(FONT_MONO)) / 2,
                     history.rows ? emptyText : "Waterfall unavailable",
                     hex(0xA9B5C9));
  } else {
    static uint16_t palette[256];
    static bool prepared = false;
    if (!prepared) {
      for (int i = 0; i < 256; ++i) palette[i] = waterfallColor(i);
      prepared = true;
    }
    for (int row = 0; row < plotH; ++row) {
      const int age = row * (WATERFALL_ROWS - 1) * 256 / (plotH - 1);
      const int age0 = age >> 8, fraction = age & 255;
      if (age0 >= history.count) break;
      const int age1 = min(age0 + 1, history.count - 1);
      const auto &a = history.rows[(history.head + WATERFALL_ROWS - 1 - age0) % WATERFALL_ROWS];
      const auto &b = history.rows[(history.head + WATERFALL_ROWS - 1 - age1) % WATERFALL_ROWS];
      uint16_t *dst = rd::buffer() + (plotY + row) * W + plotX;
      for (int col = 0; col < plotW; ++col) {
        const int pos = col * (WATERFALL_WIDTH - 1) * 256 / (plotW - 1);
        const int left = pos >> 8, right = min(left + 1, WATERFALL_WIDTH - 1), offset = pos & 255;
        const int top = (a[left] * (256 - offset) + a[right] * offset) >> 8;
        const int bottom = (b[left] * (256 - offset) + b[right] * offset) >> 8;
        dst[col] = palette[(top * (256 - fraction) + bottom * fraction) >> 8];
      }
    }
  }
  return {plotX, plotY + plotH + 1, plotW};
}

void drawWifiWaterfall(int y, int height) {
  const auto axis = drawWaterfall(sniffWaterfall(), y, height,
      "Channel waterfall", "Waiting for Wi-Fi activity");
  const auto &p = kit::pal();
  const int plotX = axis.x, axisY = axis.y, plotW = axis.width;
  const WifiChannelRange channels = sniffChannels();
  for (int channel = channels.first; channel <= channels.last; ++channel) {
    if (channel != channels.first && channel != channels.last && channel != 6 && channel != 11) continue;
    const int span = channels.last - channels.first;
    const int cx = span ? plotX + (channel - channels.first) * (plotW - 1) / span : W / 2;
    char label[4];
    snprintf(label, sizeof label, "%d", channel);
    const int half = rd::textWidth(FONT_MONO, label) / 2;
    rd::textCentered(FONT_MONO, constrain(cx, plotX + half, plotX + plotW - half),
                     axisY, label, channel == sniffChannel() ? kit::ink() : p.text2);
  }
}
