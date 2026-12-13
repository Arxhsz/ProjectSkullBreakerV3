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
  kit::header("Jammer detector", verdictNote());
  if (!receivers) {
    kit::message(ICON_RADIO, "No receivers", "Check Settings / Radios", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  kit::heroIcon(ICON_ATTACK, kit::contentTop() + 18,
                alarm ? rd::hex(0xE24C4C) : kit::ink());
  const char *labels[] = {"Status", "Band energy", "Hot channels", "Peak channel", "Peak level"};
  char v[5][28]{};
  snprintf(v[0], 28, "%s", verdictTitle());
  snprintf(v[1], 28, "%d%%", int(bandAvg + 0.5f));
  snprintf(v[2], 28, "%d / %d", hotCount, channels);
  snprintf(v[3], 28, "%d (%d MHz)", peakCh, 2400 + peakCh);
  snprintf(v[4], 28, "%d%%", int(peakVal + 0.5f));
  kit::infoTable(200, labels, v, 5, alarm ? 0 : -1);
  kit::footer(nullptr, nullptr, true);
}

void move(int) {}
void press() { if (!receivers) begin(); }

} // namespace

const AppSpec RF_JAMMER_APP = {begin, leave, draw, tick, move, press, nullptr,
    [] { return receivers > 0; }, nullptr};
