// Project Skull Breaker v3 — 2.4 GHz jammer detector (receive-only).
//
// Uses the nRF24 energy detector (RPD) across all 126 channels. Normal 2.4 GHz
// traffic (WiFi, BLE, Zigbee) is bursty and concentrated on a few channels; a
// jammer shows up as sustained high energy that is either broadband (hot across
// much of the band) or a pinned carrier on one channel. This measures energy
// only and transmits nothing, so it reports a *likelihood*, not proof — a very
// strong legitimate transmitter can look similar, which the UI makes clear.

#include <Arduino.h>
#include "apps.h"
#include "radio_checks.h"
#include "ui_kit.h"

namespace {
using namespace rx24;

uint16_t hits[channels], samples[channels];
float avg[channels];          // per-channel duty EMA, 0..100
int receivers, peakCh;
float bandAvg, peakVal;
int hotCount;
uint32_t updated, began;
bool warmed;

enum Verdict { Clear, Busy, Carrier, Broadband };
Verdict verdict;

constexpr float HOT = 75.0f;       // a channel this busy (EMA %) counts as "hot"
constexpr int BROADBAND_HOT = 25;  // this many hot channels => broadband jamming
constexpr float CARRIER = 90.0f;   // a single channel pinned this high
constexpr uint32_t WARMUP_MS = 2000;

void begin() {
  memset(hits, 0, sizeof hits);
  memset(samples, 0, sizeof samples);
  for (int c = 0; c < channels; ++c) avg[c] = 0;
  bandAvg = peakVal = 0;
  hotCount = peakCh = 0;
  verdict = Clear;
  warmed = false;
  began = updated = millis();
  receivers = start();
}
void leave() { stop(); }

void evaluate() {
  float sum = 0;
  peakVal = 0;
  peakCh = 0;
  hotCount = 0;
  for (int c = 0; c < channels; ++c) {
    sum += avg[c];
    if (avg[c] > peakVal) { peakVal = avg[c]; peakCh = c; }
    if (avg[c] >= HOT) ++hotCount;
  }
  bandAvg = sum / channels;
  if (!warmed) { verdict = Clear; return; }
  if (hotCount >= BROADBAND_HOT && bandAvg > 35.0f) verdict = Broadband;
  else if (peakVal >= CARRIER && hotCount <= 6) verdict = Carrier;
  else if (bandAvg > 20.0f || hotCount) verdict = Busy;
  else verdict = Clear;
}

bool tick() {
  if (!receivers) return false;
  sample(hits, samples, nullptr);
  if (millis() - updated < 200) return false;
  updated = millis();
  for (int c = 0; c < channels; ++c) {
    const int n = samples[c];
    const float level = n ? 100.0f * hits[c] / n : 0.0f;
    avg[c] = avg[c] * 0.8f + level * 0.2f;   // ~1 s smoothing
    samples[c] = hits[c] = 0;
  }
  if (!warmed && millis() - began >= WARMUP_MS) warmed = true;
  evaluate();
  return true;
}

const char *verdictTitle() {
  switch (verdict) {
    case Broadband: return "Broadband jamming likely";
    case Carrier:   return "Strong carrier detected";
    case Busy:      return "Normal activity";
    default:        return warmed ? "Band clear" : "Measuring...";
  }
}
const char *verdictNote() {
  switch (verdict) {
    case Broadband: return "Wide, sustained energy";
    case Carrier:   return "One channel pinned high";
    case Busy:      return "Bursty traffic, not jamming";
    default:        return warmed ? "No sustained energy" : "Learning the band";
  }
}

void draw() {
  const bool alarm = verdict == Broadband || verdict == Carrier;
  kit::header("Jammer detector", verdictTitle());
  if (!receivers) {
    kit::message(ICON_RADIO, "No receivers", "Check Settings / Radios", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  const char *labels[] = {"Status", "Band energy", "Hot channels", "Peak"};
  char v[4][28]{};
  snprintf(v[0], 28, "%s", verdictNote());
  snprintf(v[1], 28, "%d%%", int(bandAvg + 0.5f));
  snprintf(v[2], 28, "%d / %d", hotCount, channels);
  snprintf(v[3], 28, "CH%d  %d%%", peakCh, int(peakVal + 0.5f));
  const int tableBottom = kit::infoTable(kit::contentTop(), labels, v, 4, alarm ? 0 : -1);

  // Per-channel energy graph (2400..2480 MHz), so you can see where energy sits.
  const kit::Pal &p = kit::pal();
  const uint16_t hotCol = rd::hex(0xE24C4C);
  const int gx = 18, gw = 284, gTop = tableBottom + 14, gBot = 420;
  const int gh = gBot - gTop;
  const int bw = gw / channels; // ~2 px per channel
  rd::fillRect(gx, gBot + 1, gw, 1, p.border);
  for (int c = 0; c < channels; ++c) {
    int bh = int(avg[c] / 100.0f * gh + 0.5f);
    if (!bh && avg[c] > 0) bh = 1;
    if (bh) rd::fillRect(gx + c * gw / channels, gBot - bh, bw < 1 ? 1 : bw, bh,
                         avg[c] >= HOT ? hotCol : kit::ink());
  }
  rd::text(kit::fSmall(), gx, gBot + 5, "2400", p.text3);
  rd::textRight(kit::fSmall(), gx + gw, gBot + 5, "2480 MHz", p.text3);
  kit::footer(nullptr, nullptr, true);
}

void move(int) {}
void press() { if (!receivers) begin(); }

} // namespace

const AppSpec RF_JAMMER_APP = {begin, leave, draw, tick, move, press, nullptr,
    [] { return receivers > 0; }, nullptr};
