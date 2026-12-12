#include <Arduino.h>
#include "apps.h"
#include "radio_checks.h"
#include "ui_kit.h"

namespace {
using namespace rx24;
enum View { Spectrum, Noise, Bands, Diagnostic };
View view;
constexpr int rows = 72;
uint16_t hits[channels], samples[channels];
uint8_t history[rows][channels], mean[rows], peak[rows];
int head, frames, selected, family, receivers;
uint32_t updated, perRadio[3], lastPacket;
bool paused, expanded;

void begin(View v) {
  view = v;
  selected = v == Diagnostic ? 76 : 37;
  family = head = frames = 0;
  paused = expanded = false;
  memset(history, 0, sizeof history);
  memset(mean, 0, sizeof mean);
  memset(peak, 0, sizeof peak);
  memset(hits, 0, sizeof hits);
  memset(samples, 0, sizeof samples);
  memset(perRadio, 0, sizeof perRadio);
  lastPacket = 0;
  receivers = start(view == Diagnostic, selected);
  updated = millis();
}

bool tick() {
  if (!receivers || paused) return false;
  if (view == Diagnostic) {
    if (diagnostics(selected, perRadio)) lastPacket = millis();
    if (millis() - updated < 250) return false;
    updated = millis();
    return true;
  }
  sample(hits, samples);
  if (millis() - updated < 200) return false;
  updated = millis();
  head = (head + 1) % rows;
  frames = min(rows, frames + 1);
  unsigned total = 0, checks = 0;
  peak[head] = 0;
  for (int ch = 0; ch < channels; ++ch) {
    const int n = samples[ch];
    uint8_t &level = history[head][ch];
    level = n ? (100 * hits[ch] + n / 2) / n : 0;
    if (level > peak[head]) peak[head] = level;
    total += hits[ch];
    checks += n;
    samples[ch] = hits[ch] = 0;
  }
  mean[head] = checks ? (100 * total + checks / 2) / checks : 0;
  if (!checks) { stop(); receivers = 0; }
  if (frames == 5) Serial.printf("rx24: %u samples, %u hits\n", checks, total);
  return true;
}

void move(int steps) {
  if (view == Noise || !receivers) return;
  if (view == Bands) {
    family = ((family + steps) % 3 + 3) % 3;
    return;
  }
  selected = constrain(selected + steps, 0, channels - 1);
  if (view == Diagnostic) {
    memset(perRadio, 0, sizeof perRadio);
    lastPacket = 0;
    receivers = start(true, selected);
  }
}
void press() {
  if (!receivers || view == Diagnostic) { begin(view); return; }
  if (view == Spectrum) { expanded = !expanded; return; }
  paused = !paused;
  if (paused) stop();
  else { receivers = start(false, selected); updated = millis(); }
}

const AAFont &small() { return kit::fSmall(); }
void caption(int y, const char *label, const char *value) {
  rd::text(small(), 18, y, label, kit::pal().text2);
  rd::textRight(small(), 302, y, value, kit::ink());
}
uint16_t heat(int v) {
  const auto &p = kit::pal();
  if (!v) return p.surf;
  if (v <= 15) return rd::blend(rd::hex(0x14C9C3), p.surf, 75 + 12 * v);
  if (v < 50) return rd::blend(rd::hex(0xFFD043), rd::hex(0x14C9C3), (v - 15) * 255 / 35);
  return rd::blend(rd::hex(0xFF434F), rd::hex(0xFFD043), (v - 50) * 255 / 50);
}
void waterfall(int y, int scale) {
  const auto &p = kit::pal();
  rd::fillRoundRect(12, y - 6, 296, rows * scale + 12, 10, p.surf);
  for (int r = 0; r < frames; ++r) {
    const auto &line = history[(head + rows - r) % rows];
    for (int ch = 0; ch < channels; ++ch)
      if (line[ch]) rd::fillRect(34 + 2 * ch, y + r * scale, 2, scale, heat(line[ch]));
  }
  if (view == Spectrum)
    rd::line(34 + selected * 2, y, 34 + selected * 2, y + rows * scale - 1, p.text, 116);
  const int base = y + rows * scale + 12;
  rd::text(small(), 18, base, "2400", p.text2);
  rd::textCentered(small(), 160, base, "MHz", p.text2);
  rd::textRight(small(), 302, base, "2525", p.text2);
}
void graphs() {
  const auto &p = kit::pal();
  char left[36], right[32];
  if (view == Spectrum) {
    snprintf(left, sizeof left, "CH %d   /   %d MHz", selected, 2400 + selected);
    snprintf(right, sizeof right, "%u%% hits", unsigned(history[head][selected]));
  } else {
    snprintf(left, sizeof left, "Mean %u%%", unsigned(mean[head]));
    snprintf(right, sizeof right, "Peak %u%%", unsigned(peak[head]));
  }
  caption(108, left, right);
  if (expanded) { waterfall(136, 3); caption(397, "Newest at top", "Hit rate"); return; }
  rd::fillRoundRect(12, 134, 296, 96, 10, p.surf);
  for (int k = 0; k < 5; ++k) rd::fillRect(34, 142 + k * 20, 252, 1, p.line);
  if (view == Spectrum) {
    for (int ch = 0; ch < channels; ++ch) {
      const int v = history[head][ch], h = (v * 80 + 99) / 100;
      if (h) rd::fillRect(34 + ch * 2, 222 - h, 2, h, heat(v));
    }
    rd::fillRect(34 + selected * 2, 140, 2, 84, kit::ink());
  } else {
    for (int r = 1; r < frames; ++r) {
      const int a = (head + rows - r) % rows, b = (a + 1) % rows;
      const float x = 285 - r * 3.5f;
      rd::line(x, 222 - peak[a] * .8f, x + 3.5f, 222 - peak[b] * .8f, kit::ink());
      rd::line(x, 222 - mean[a] * .8f, x + 3.5f, 222 - mean[b] * .8f, p.text);
    }
  }
  caption(241, "Waterfall", "Newest at top");
  waterfall(270, 2);
}
void bands() {
  const auto &p = kit::pal();
  const char *names[] = {"WiFi", "BLE advertising", "Zigbee"};
  const int n = family == 0 ? 14 : family == 1 ? 3 : 16;
  const int ble[] = {2,26,80};
  caption(111, names[family], "Mean hit rate");
  for (int i = 0; i < n; ++i) {
    const int center = family == 0 ? (i == 13 ? 84 : 12 + 5*i) :
                       family == 1 ? ble[i] : 5 + 5*i;
    const int radius = family == 0 ? 9 : 1;
    unsigned total = 0;
    for (int r = 0; r < frames; ++r)
      for (int c = center - radius; c <= center + radius; ++c)
        total += history[(head + rows - r) % rows][c];
    const int bins = frames * (radius * 2 + 1);
    const int pct = bins ? (total + bins / 2) / bins : 0;
    const int y = 139 + i * (family == 1 ? 68 : 17);
    char label[12], value[12];
    snprintf(label, sizeof label, "%d", i + (family == 0 ? 1 : family == 1 ? 37 : 11));
    snprintf(value, sizeof value, "%d%%", pct);
    rd::text(small(), 18, y, label, p.text);
    rd::fillRect(50, y + 4, 196, 6, p.border);
    if (pct) rd::fillRect(50, y + 4, (196 * pct + 99) / 100, 6, kit::ink());
    rd::textRight(small(), 302, y, value, p.text);
    if (family == 1) {
      snprintf(label, sizeof label, "%d MHz", 2400 + center);
      rd::text(small(), 50, y + 21, label, p.text2);
    }
  }
  rd::textCentered(small(), 160, 419, "Energy only / bands overlap", p.text2);
}

void draw() {
  const char *titles[] = {"Spectrum scanner", "Noise analyzer", "Channel activity", "ESB receiver"};
  char sub[48];
  snprintf(sub, sizeof sub, "%d RX  /  %s", receivers, paused ? "Paused" :
           view == Diagnostic ? "V2 test frames only" : "Energy detector");
  kit::header(titles[view], sub);
  if (!receivers) {
    kit::message(ICON_RADIO, "No receivers", "Check Settings / Radios", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  if (view == Diagnostic) {
    const char *labels[] = {"Channel", "Frequency", "Frame", "NRF24 #1", "NRF24 #2", "NRF24 #3", "Last received"};
    char v[7][28] = {};
    snprintf(v[0], 28, "%d", selected);
    snprintf(v[1], 28, "%d MHz", 2400 + selected);
    snprintf(v[2], 28, "SBT2 / 16 bytes");
    for (int i = 0; i < 3; ++i) snprintf(v[i+3], 28, "%lu", (unsigned long)perRadio[i]);
    if (lastPacket) snprintf(v[6], 28, "%lu s ago", (unsigned long)((millis() - lastPacket)/1000));
    else snprintf(v[6], 28, "Waiting");
    kit::infoTable(113, labels, v, 7, 0);
    rd::textCentered(small(), 160, 385, "Counts per receiver", kit::pal().text2);
    rd::textCentered(small(), 160, 407, "Auto-ack off", kit::pal().text2);
  } else if (view == Bands) bands();
  else graphs();
  kit::footer(view == Noise ? nullptr : view == Bands ? "band" : "channel",
              view == Diagnostic ? "reset" : view == Spectrum ? (expanded ? "split" : "expand") :
              paused ? "resume" : "pause", true);
}
bool awake() { return receivers && !paused; }
}
const AppSpec RF_SPECTRUM_APP = {[] { begin(Spectrum); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_NOISE_APP = {[] { begin(Noise); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_BANDS_APP = {[] { begin(Bands); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_ESB_APP = {[] { begin(Diagnostic); }, rx24::stop, draw, tick, move, press, nullptr, awake};
