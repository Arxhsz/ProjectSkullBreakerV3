// Project Skull Breaker v3 — WiFi apps: network scanner (list, details,
// live signal monitor) and channel analyzer with a receive-only waterfall.

#include <Arduino.h>
#include <math.h>
#include <string.h>
#include "apps.h"
#include "mac_vendor.h"
#include "render.h"
#include "settings.h"
#include "storage.h"
#include "ui_kit.h"
#include "wifi_scan.h"
#include "wifi_ssid_groups.h"
#include "wifi_sniff.h"
#include "wifi_waterfall.h"

namespace {
using rd::hex;
using rd::W;

const char *ssidOr(const WifiAp &a) { return a.ssid[0] ? a.ssid : "Hidden network"; }

void scanRangeText(char *out, size_t size) {
  const WifiChannelRange channels = wifiScanChannels();
  snprintf(out, size, "Scanning channels %d-%d", channels.first, channels.last);
}

// Scanning animation phase (redrawn every 300 ms while a scan runs).
uint32_t animAt = 0;
int dots = 0;
bool animTick() {
  if (millis() - animAt < 300) return false;
  animAt = millis();
  dots = (dots + 1) % 4;
  return true;
}
const char *dotsText(const char *base) {
  static char b[32];
  snprintf(b, sizeof b, "%s%.*s", base, dots, "...");
  return b;
}

// ================================================================ Scanner
enum class View : uint8_t { List, Detail, Monitor };
View view = View::List;
int sel = 0, top = 0;
WifiAp detail; // copy: stays valid while a rescan replaces the list
uint16_t detailChMask = 0; // channels of the selected SSID group
int detailCount = 0;
// Scan again / Save to SD are long-press actions, not list rows (knob held =
// save, BOOT held = rescan), so the list is nothing but networks.

// The scan returns one entry per BSSID. Fold entries that share a name into
// one row that shows their channels. Keep unnamed entries separate.
SsidGroup groups[WIFI_MAX_APS];
int groupN = 0;

void refreshGroups() {
  groupN = groupWifiSsids(wifiAp, wifiApCount(), groups);
  sel = constrain(sel, 0, max(0, groupN - 1));
}

// Signal monitor samples (dBm, 0 = not heard), newest at the end.
constexpr int SAMPLES = 96;
int8_t samples[SAMPLES];
int sampleCount = 0;
int8_t lastRssi = 0;

void scanEnter() {
  view = View::List;
  sel = top = 0;
  refreshGroups();
  wifiRadioOn();
  wifiScanStart();
}

void scanExit() { wifiRadioOff(); }

void listRow(int i, kit::Row &r) {
  static char facts[48];
  const SsidGroup &group = groups[i];
  const WifiAp &a = wifiAp(group.rep);
  char channels[24];
  formatWifiChannels(group.channels, channels);
  r.bars = (int8_t)wifiBars(a.rssi);
  r.label = ssidOr(a);
  r.trail = kit::TR_CHEVRON;
  snprintf(facts, sizeof facts, "Ch %s  |  %d dBm", channels, a.rssi);
  r.sub = macVendor(a.bssid);
  r.subValue = facts;
}

void drawList() {
  char sub[40];
  if (wifiScanning() && groupN == 0) {
    kit::header("Scan networks", "2.4 GHz access points");
    scanRangeText(sub, sizeof sub);
    kit::message(ICON_WIFI, dotsText("Scanning"), sub, kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  snprintf(sub, sizeof sub,
           wifiScanning() ? "Scanning..." : "%d nearby  -  hold: save / rescan",
           groupN);
  kit::header("Scan networks", sub);
  kit::list(sel, top, groupN, listRow);
  kit::footer("move", "details", true);
}

void drawDetail() {
  kit::header(ssidOr(detail), detailCount > 1 ? "Strongest access point" : "Access point");
  static const char *const keys[] = {"BSSID", "Vendor", "Channels", "Signal", "Quality", "Security", "Band"};
  char bssid[18], signal[16], quality[8];
  char channels[24];
  formatWifiChannels(detailChMask, channels);
  wifiFormatBssid(detail.bssid, bssid);
  snprintf(signal, sizeof signal, "%d dBm", detail.rssi);
  snprintf(quality, sizeof quality, "%d%%", wifiQuality(detail.rssi));
  const char *const values[] = {bssid, macVendor(detail.bssid), channels, signal, quality,
                               wifiAuthName(detail.auth), "2.4 GHz"};
  const int y = kit::infoTable(kit::contentTop(), keys, values, 7, 1);
  kit::Row r;
  r.icon = ICON_RADIO;
  r.label = "Signal monitor";
  r.sub = "Live strength, for finding it";
  r.trail = kit::TR_CHEVRON;
  kit::row(y + 8, r, true);
  kit::footer(nullptr, "monitor", true);
}

// Live signal: big number, quality bar, scrolling graph.
void drawMonitor() {
  const kit::Pal &p = kit::pal();
  char sub[40];
  snprintf(sub, sizeof sub, "Live signal  -  channel %u", detail.channel);
  kit::header(ssidOr(detail), sub);
  const int y0 = kit::contentTop();
  char big[12];
  if (lastRssi) snprintf(big, sizeof big, "%d", lastRssi);
  else snprintf(big, sizeof big, "--");
  const AAFont &fb = kit::fBig();
  const int bw = rd::textWidth(fb, big);
  const int bx = (W - bw - 50) / 2;
  rd::text(fb, bx, y0 + 6, big, lastRssi ? p.text : p.text3);
  rd::text(kit::fSmall(), bx + bw + 8, y0 + 6 + fb.ascent - kit::fSmall().ascent, "dBm", p.text2);

  // quality bar
  const int q = lastRssi ? wifiQuality(lastRssi) : 0;
  const int qy = y0 + 6 + rd::lineHeight(fb) + 10, qx = 24, qw = W - 48;
  rd::fillRoundRect(qx, qy, qw, 8, 4, p.surfSel);
  if (q) rd::fillRoundRect(qx, qy, max(8, qw * q / 100), 8, 4, kit::accent());
  char qs[32];
  snprintf(qs, sizeof qs, lastRssi ? "%d%% quality" : "Not heard - move closer", q);
  rd::textCentered(kit::fSmall(), W / 2, qy + 16, qs, p.text2);

  // graph: -30 (top) .. -100 (bottom) dBm
  const int gx = 40, gw = W - 56, gy = qy + 52, gh = kit::contentBottom() - gy - 14;
  for (int db = -40; db >= -90; db -= 25) {
    const int y = gy + (int)((-30 - db) * gh / 70.f);
    rd::fillRect(gx, y, gw, 1, p.line);
    char l[8];
    snprintf(l, sizeof l, "%d", db);
    rd::textRight(kit::fSmall(), gx - 6, y - rd::lineHeight(kit::fSmall()) / 2, l, p.text3);
  }
  rd::fillRect(gx, gy + gh, gw, 1, p.border);
  auto yOf = [&](int rssi) {
    float v = (-30.f - rssi) / 70.f;
    v = v < 0 ? 0 : (v > 1 ? 1 : v);
    return gy + v * gh;
  };
  const float step = (float)gw / (SAMPLES - 1);
  const int first = SAMPLES - sampleCount;
  for (int i = 1; i < sampleCount; i++) {
    const int8_t a = samples[i - 1], b = samples[i];
    if (!a || !b) continue;
    rd::line(gx + (first + i - 1) * step, yOf(a), gx + (first + i) * step, yOf(b), kit::accent(), 255, 2);
  }
  if (sampleCount && samples[sampleCount - 1])
    rd::fillCircle(gx + (SAMPLES - 1) * step, yOf(samples[sampleCount - 1]), 4, kit::accent());
  kit::footer(nullptr, nullptr, true);
}

void scanDraw() {
  switch (view) {
    case View::List: drawList(); break;
    case View::Detail: drawDetail(); break;
    case View::Monitor: drawMonitor(); break;
  }
}

void pushSample(int8_t v) {
  if (sampleCount < SAMPLES) samples[sampleCount++] = v;
  else {
    memmove(samples, samples + 1, SAMPLES - 1);
    samples[SAMPLES - 1] = v;
  }
}

bool scanTick() {
  const uint32_t previousScans = wifiScansDone();
  const WifiScanState st = wifiScanPoll();
  const bool fullScanFinished = wifiScansDone() != previousScans;
  if (fullScanFinished) refreshGroups();
  if (view == View::Monitor) {
    if (st == WifiScanState::Done && !fullScanFinished) {
      lastRssi = wifiTargetRssi();
      pushSample(lastRssi);
    }
    if (!wifiScanning()) wifiScanTarget(detail.bssid, detail.channel);
    return st == WifiScanState::Done || st == WifiScanState::Failed;
  }
  if (st == WifiScanState::Done || st == WifiScanState::Failed) return true;
  return st == WifiScanState::Running && groupN == 0 && animTick();
}

void scanMove(int steps) {
  if (view == View::List) kit::moveList(steps, sel, top, groupN, listRow);
}

void scanSelect() {
  if (view == View::Detail) {
    view = View::Monitor;
    sampleCount = 0;
    lastRssi = detail.rssi;
    pushSample(lastRssi);
    return;
  }
  if (view != View::List) return;
  if (sel < groupN) {
    const SsidGroup &group = groups[sel];
    detail = wifiAp(group.rep);
    detailChMask = group.channels;
    detailCount = group.count;
    view = View::Detail;
  }
}

// Long-press actions (knob held = save to SD, BOOT held = rescan).
void scanHold(int which) {
  if (view != View::List) return;
  if (which == 0) {
    char msg[44];
    wifiSaveScan(msg, sizeof msg);
    uiToast(msg, ICON_SD);
  } else {
    wifiScanStart();
  }
}

bool scanBack() {
  if (view == View::Monitor) {
    view = View::Detail;
    return true;
  }
  if (view == View::Detail) {
    view = View::List;
    return true;
  }
  return false;
}

bool scanAwake() { return true; } // keep the screen on while browsing the list

// ========================================================== Channels
// Each AP is a hump over the channels it occupies (20 MHz = +-2 channels),
// as high as its signal. Rescans every few seconds while open.
uint32_t lastChanScan = 0;
uint32_t lastChanWaterfallDraw = 0;
bool chanWaterfall = false;

void chanEnter() {
  chanWaterfall = false;
  wifiRadioOn();
  wifiScanStart();
  lastChanScan = millis();
}

void chanExit() {
  if (chanWaterfall) sniffStop();
  else wifiRadioOff();
}

void chanSelect() {
  chanExit();
  if (chanWaterfall) {
    chanEnter();
  } else {
    chanWaterfall = true;
    sniffStart(true);
    lastChanWaterfallDraw = millis();
  }
}

bool chanTick() {
  if (chanWaterfall) {
    sniffPoll();
    const uint32_t now = millis();
    if (now - lastChanWaterfallDraw < 65) return false;
    lastChanWaterfallDraw = now;
    return true;
  }
  const WifiScanState st = wifiScanPoll();
  if (st == WifiScanState::Idle && millis() - lastChanScan > 4000) {
    wifiScanStart();
    lastChanScan = millis();
  }
  if (st == WifiScanState::Done) return true;
  return wifiScansDone() == 0 && animTick();
}

// Overlap-weighted crowding of channel ch (lower = better).
float crowding(int ch) {
  float s = 0;
  for (int i = 0; i < wifiApCount(); i++) {
    const WifiAp &a = wifiAp(i);
    const int d = abs((int)a.channel - ch);
    if (d < 5) s += (a.rssi + 100) * (5 - d) / 5.f;
  }
  return s;
}

const uint32_t HUMP_COLORS[] = {0x39FF14, 0x00D9FF, 0xFF304F, 0xB66CFF, 0xFFE500,
                                0xFF8A00, 0x2EE6A8, 0xFF5CC8, 0x6C8CFF, 0xEEEEEE};

void chanDraw() {
  if (chanWaterfall) {
    char sub[40];
    const WifiChannelRange channels = sniffChannels();
    snprintf(sub, sizeof sub, "Ch %d-%d   |   Listening on %d", channels.first, channels.last, sniffChannel());
    kit::header("Channels", sub);
    drawWifiWaterfall(kit::contentTop(), kit::contentBottom() - kit::contentTop() - 9);
    kit::footer(nullptr, "channel graph", true);
    return;
  }
  const kit::Pal &p = kit::pal();
  char sub[40];
  if (wifiScansDone() == 0) {
    kit::header("Channels", "2.4 GHz channel use");
    scanRangeText(sub, sizeof sub);
    kit::message(ICON_RADIO, dotsText("Scanning"), sub, kit::ink());
    kit::footer(nullptr, "waterfall", true);
    return;
  }
  const WifiChannelRange channels = wifiScanChannels();
  snprintf(sub, sizeof sub, "%d networks   |   Ch %d-%d", wifiApCount(), channels.first, channels.last);
  kit::header("Channels", sub);
  const AAFont &fs = kit::fSmall();
  const int x0 = 44, x1 = W - 12, yTop = kit::contentTop() + 6, yBot = 326;
  const int span = channels.last - channels.first + 4;
  auto chX = [&](float ch) { return x0 + (ch - channels.first + 2.f) * (x1 - x0) / span; };
  auto dbY = [&](float db) {
    float v = (-25.f - db) / 70.f;
    v = v < 0 ? 0 : (v > 1 ? 1 : v);
    return yTop + v * (yBot - yTop);
  };
  for (int db = -30; db >= -90; db -= 20) {
    const int y = (int)dbY(db);
    rd::fillRect(x0, y, x1 - x0, 1, p.line);
    char l[6];
    snprintf(l, sizeof l, "%d", db);
    rd::textRight(fs, x0 - 6, y - rd::lineHeight(fs) / 2, l, p.text3);
  }
  rd::fillRect(x0, yBot, x1 - x0, 1, p.border);
  for (int ch = channels.first; ch <= channels.last; ch++) {
    char l[4];
    snprintf(l, sizeof l, "%d", ch);
    const bool main3 = ch == 1 || ch == 6 || ch == 11;
    rd::textCentered(fs, (int)chX(ch), yBot + 6, l, main3 ? p.text : p.text3);
  }
  // humps, weakest first so strong ones sit on top
  for (int i = wifiApCount() - 1; i >= 0; i--) {
    const WifiAp &a = wifiAp(i);
    const uint16_t c = hex(HUMP_COLORS[i % 10]);
    const float peak = dbY(a.rssi), base = (float)yBot;
    float px = chX(a.channel - 2.f), py = base;
    for (int s = 1; s <= 16; s++) {
      const float u = s / 16.f;                  // 0..1 across 4 channels
      const float h = fminf(1.f, 3.2f * fminf(u, 1.f - u));
      const float x = chX(a.channel - 2.f + 4.f * u), y = base - h * (base - peak);
      for (int col = (int)px; col < (int)x; col++) // soft fill under the curve
        rd::line(col, py + (y - py) * (col - px) / (x - px), col, base, c, 28);
      rd::line(px, py, x, y, c, 255, 2);
      px = x;
      py = y;
    }
  }
  // labels for the 4 strongest
  int placed = 0;
  int lastX[4] = {-999, -999, -999, -999};
  for (int i = 0; i < wifiApCount() && placed < 4; i++) {
    const WifiAp &a = wifiAp(i);
    const int x = (int)chX(a.channel);
    bool clash = false;
    for (int k = 0; k < placed; k++) clash |= abs(lastX[k] - x) < 40;
    if (clash) continue;
    char b[16];
    rd::textCentered(fs, x, (int)dbY(a.rssi) - rd::lineHeight(fs) - 3, kit::fit(fs, ssidOr(a), 76, b, sizeof b),
                     hex(HUMP_COLORS[i % 10]));
    lastX[placed++] = x;
  }
  // best of the non-overlapping channels
  int best = 0;
  for (int ch : {1, 6, 11})
    if (channels.contains(ch) && (!best || crowding(ch) < crowding(best))) best = ch;
  if (!best) {
    best = channels.first;
    for (int ch = best + 1; ch <= channels.last; ++ch)
      if (crowding(ch) < crowding(best)) best = ch;
  }
  int count[3] = {0, 0, 0};
  for (int i = 0; i < wifiApCount(); i++) {
    const int c = wifiAp(i).channel;
    count[c <= 3 ? 0 : (c <= 8 ? 1 : 2)]++;
  }
  static const char *const k[3] = {"Least crowded", "Near ch 1 / 6 / 11", "Last scan"};
  char v[3][28];
  snprintf(v[0], 28, "Channel %d", best);
  snprintf(v[1], 28, "%d / %d / %d", count[0], count[1], count[2]);
  snprintf(v[2], 28, "%lu s ago", (unsigned long)(wifiScanAgeMs() / 1000));
  kit::infoTable(yBot + 30, k, v, 2, 0);
  kit::footer(nullptr, "waterfall", true);
}

} // namespace

const AppSpec WIFI_SCAN_APP = {scanEnter, scanExit,  scanDraw,  scanTick, scanMove,
                               scanSelect, scanBack, scanAwake, scanHold};
const AppSpec WIFI_CHANNELS_APP = {chanEnter, chanExit, chanDraw, chanTick, nullptr, chanSelect, nullptr,
                                   [] { return true; }};
