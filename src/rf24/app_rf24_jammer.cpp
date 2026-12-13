// Project Skull Breaker v3 — 2.4 GHz jammer detector (receive-only).
//
// Uses the nRF24 energy detector (RPD) across all 126 channels (2400..2525 MHz).
// Normal 2.4 GHz traffic (WiFi, BLE, Zigbee) is bursty and lives only in the
// lower ~2400-2483 MHz; a jammer is a *continuous* emitter. We flag:
//   * Narrowband — a few channels pinned high, window after window. A real
//     signal stays put; bursty WiFi does not sustain, and a WiFi channel is
//     ~20 nRF24 channels wide, so a narrow sustained run is not WiFi.
//   * Broadband  — energy smeared across much of the band, or energy up in the
//     2483-2525 MHz "quiet zone" where no legitimate 2.4 GHz device operates.
// RPD is a 1-bit detector with a fixed ~-64 dBm floor, so a weak/distant source
// may not register at all. This transmits nothing and reports a *likelihood*,
// not proof — a strong continuous legitimate transmitter can look the same.

#include <Arduino.h>
#include "apps.h"
#include "radio_checks.h"
#include "ui_kit.h"

namespace {
using namespace rx24;

uint16_t hits[channels], samples[channels];
float avg[channels];          // per-channel duty EMA, 0..100
uint16_t streak[channels];    // consecutive windows at/above HOT
int receivers, peakCh, hotCount, sustainedCount, spreadCount, upperSpread, maxRun;
float bandAvg, peakVal;
uint32_t updated, began, dumped;
bool warmed;

enum Verdict { Clear, Busy, Narrow, Broadband };
Verdict verdict;

constexpr float HOT = 40.0f;      // channel duty EMA % that counts as "elevated"
constexpr float FAINT = 22.0f;      // faint energy, for broadband-spread detection
constexpr int SUSTAIN = 3;        // elevated this many ~200 ms windows => continuous
constexpr int NARROW_MAX = 6;     // a sustained run this narrow => jammer, not WiFi
constexpr int SPREAD_WIDE = 80;   // this many faintly-lit channels => broadband
constexpr int UPPER0 = 90;        // channels >= this are the 2483+ MHz quiet zone
constexpr int UPPER_HOT = 12;     // this much energy up there => not WiFi/BLE
constexpr uint32_t WARMUP_MS = 1500;

uint16_t severity() { // status colour by how bad it looks
  switch (verdict) {
    case Broadband: return rd::hex(0xE24C4C); // red
    case Narrow:    return rd::hex(0xE8833A); // orange
    case Busy:      return rd::hex(0xD8A24A); // amber
    default:        return rd::hex(0x3FB950); // green
  }
}

void begin() {
  memset(hits, 0, sizeof hits);
  memset(samples, 0, sizeof samples);
  memset(streak, 0, sizeof streak);
  for (int c = 0; c < channels; ++c) avg[c] = 0;
  bandAvg = peakVal = 0;
  hotCount = sustainedCount = spreadCount = upperSpread = maxRun = peakCh = 0;
  verdict = Clear;
  warmed = false;
  began = updated = dumped = millis();
  receivers = start();
}
void leave() { stop(); }

void evaluate() {
  float sum = 0;
  peakVal = 0;
  peakCh = 0;
  hotCount = sustainedCount = spreadCount = upperSpread = maxRun = 0;
  int run = 0;
  for (int c = 0; c < channels; ++c) {
    sum += avg[c];
    if (avg[c] > peakVal) { peakVal = avg[c]; peakCh = c; }
    if (avg[c] >= FAINT) {
      ++spreadCount;
      if (c >= UPPER0) ++upperSpread;
    }
    if (avg[c] >= HOT) ++hotCount;
    if (streak[c] >= SUSTAIN) {
      ++sustainedCount;
      if (++run > maxRun) maxRun = run;
    } else {
      run = 0;
    }
  }
  bandAvg = sum / channels;
  if (!warmed) { verdict = Clear; return; }
  if (spreadCount >= SPREAD_WIDE || upperSpread >= UPPER_HOT) verdict = Broadband;
  else if (sustainedCount >= 1 && maxRun <= NARROW_MAX)       verdict = Narrow;
  else if (hotCount > 0 || bandAvg > 8.0f)                    verdict = Busy;
  else                                                        verdict = Clear;
}

// 1 Hz diagnostic so a missed jammer can be tuned from real numbers.
void dump() {
  if (millis() - dumped < 1000) return;
  dumped = millis();
  Serial.printf("jammer: band=%.0f%% hot=%d sust=%d spread=%d upper=%d run=%d peak=CH%d/%.0f%% [",
                bandAvg, hotCount, sustainedCount, spreadCount, upperSpread, maxRun, peakCh, peakVal);
  int shown = 0;
  for (int c = 0; c < channels && shown < 10; ++c)
    if (avg[c] >= FAINT) { Serial.printf("%s%d:%.0f", shown ? " " : "", c, avg[c]); ++shown; }
  Serial.println("]");
}

bool tick() {
  if (!receivers) return false;
  sample(hits, samples, nullptr);
  if (millis() - updated < 200) return false;
  updated = millis();
  for (int c = 0; c < channels; ++c) {
    const int n = samples[c];
    const float level = n ? 100.0f * hits[c] / n : 0.0f;
    avg[c] = avg[c] * 0.7f + level * 0.3f;   // ~0.7 s smoothing
    if (avg[c] >= HOT) { if (streak[c] < 60000) streak[c] = streak[c] + 1; }
    else streak[c] = 0;
    samples[c] = hits[c] = 0;
  }
  if (!warmed && millis() - began >= WARMUP_MS) warmed = true;
  evaluate();
  dump();
  return true;
}

const char *verdictTitle() {
  switch (verdict) {
    case Broadband: return "Broadband jamming likely";
    case Narrow:    return "Jamming likely";
    case Busy:      return "Normal activity";
    default:        return warmed ? "Band clear" : "Measuring...";
  }
}
const char *verdictNote() {
  static char buf[28];
  switch (verdict) {
    case Broadband:
      snprintf(buf, sizeof buf, "Wide energy, %d ch", spreadCount);
      return buf;
    case Narrow:
      if (sustainedCount == 1)
        snprintf(buf, sizeof buf, "CH%d pinned (%d MHz)", peakCh, 2400 + peakCh);
      else
        snprintf(buf, sizeof buf, "%d channels pinned", sustainedCount);
      return buf;
    case Busy: return "Bursty traffic, not jamming";
    default:   return warmed ? "No sustained energy" : "Learning the band";
  }
}

void draw() {
  kit::header("Jammer detector", nullptr);
  if (!receivers) {
    kit::message(ICON_RADIO, "No receivers", "Check Settings / Radios", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  const kit::Pal &p = kit::pal();
  const uint16_t sev = severity();

  // Verdict banner: a coloured dot + the verdict in the severity colour.
  const int by = kit::contentTop();
  rd::fillRoundRect(16, by, 288, 46, 12, p.surf);
  rd::fillRoundRect(30, by + 17, 12, 12, 6, sev);
  rd::text(kit::fBody(), 52, by + 15, verdictTitle(), sev);

  const char *labels[] = {"Status", "Band energy", "Hot / Sustained", "Peak"};
  char v[4][28]{};
  snprintf(v[0], 28, "%s", verdictNote());
  snprintf(v[1], 28, "%d%%", int(bandAvg + 0.5f));
  snprintf(v[2], 28, "%d / %d", hotCount, sustainedCount);
  snprintf(v[3], 28, "CH%d  %d%%", peakCh, int(peakVal + 0.5f));
  const int tableBottom = kit::infoTable(by + 56, labels, v, 4, -1);

  // Per-channel energy graph across 2400..2525 MHz, so you can see where energy
  // sits. Bars at/above HOT take the severity colour.
  const int gx = 18, gw = 284, gTop = tableBottom + 14, gBot = 420;
  const int gh = gBot - gTop;
  const int bw = gw / channels < 1 ? 1 : gw / channels;
  rd::fillRect(gx, gBot + 1, gw, 1, p.border);
  for (int c = 0; c < channels; ++c) {
    int bh = int(avg[c] / 100.0f * gh + 0.5f);
    if (!bh && avg[c] > 0) bh = 1;
    if (bh) rd::fillRect(gx + c * gw / channels, gBot - bh, bw, bh,
                         avg[c] >= HOT ? sev : kit::ink());
  }
  rd::text(kit::fSmall(), gx, gBot + 5, "2400", p.text3);
  rd::textRight(kit::fSmall(), gx + gw, gBot + 5, "2525 MHz", p.text3);
  kit::footer(nullptr, nullptr, true);
}

void move(int) {}
void press() { if (!receivers) begin(); }

} // namespace

const AppSpec RF_JAMMER_APP = {begin, leave, draw, tick, move, press, nullptr,
    [] { return receivers > 0; }, nullptr};
