// Project Skull Breaker v3 — WiFi apps: network scanner (list, details,
// live signal monitor) and channel analyzer with a receive-only waterfall.

#include <Arduino.h>
#include <Preferences.h>
#include <algorithm>
#include <math.h>
#include <string.h>
#include "apps.h"
#include "mac_vendor.h"
#include "render.h"
#include "radio_snapshot.h"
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
// Scan again / Save to SD are long-press actions, not list rows (knob held =
// save, BOOT held = rescan), so the list is nothing but networks.

// The scan returns one entry per BSSID. Fold entries that share a name into
// one row that shows their channels. Keep unnamed entries separate.
SsidGroup groups[WIFI_MAX_APS];
int groupN = 0;
constexpr int PIN_LIMIT = 12, PIN_HISTORY = 16;
char pinnedNames[PIN_LIMIT][sizeof(WifiAp::ssid)]{};
int8_t pinnedSignal[PIN_LIMIT][PIN_HISTORY]{};
bool pinsLoaded;

int pinIndex(const char *name) {
  if (!name[0]) return -1;
  for (int i = 0; i < PIN_LIMIT; ++i) if (!strcmp(name, pinnedNames[i])) return i;
  return -1;
}

void loadPins() {
  if (pinsLoaded) return;
  Preferences prefs;
  if (prefs.begin("sb3", true) && prefs.getBytesLength("wifiPins") == sizeof pinnedNames) {
    prefs.getBytes("wifiPins", pinnedNames, sizeof pinnedNames);
    for (auto &name : pinnedNames) name[sizeof name - 1] = 0;
  }
  pinsLoaded = true;
}

void updatePinHistory() {
  for (int i = 0; i < PIN_LIMIT; ++i) {
    if (!pinnedNames[i][0]) continue;
    int8_t reading = 0;
    for (int j = 0; j < groupN; ++j) {
      const auto &a = wifiAp(groups[j].rep);
      if (!strcmp(a.ssid, pinnedNames[i])) { reading = a.rssi; break; }
    }
    auto &history = pinnedSignal[i];
    memmove(history, history + 1, sizeof history - 1);
    history[PIN_HISTORY - 1] = reading;
  }
}

void refreshGroups();

void togglePin() {
  if (!detail.ssid[0]) { uiToast("Hidden SSIDs cannot be pinned"); return; }
  int i = pinIndex(detail.ssid);
  const bool removing = i >= 0;
  if (!removing) {
    for (i = 0; i < PIN_LIMIT && pinnedNames[i][0]; ++i) {}
    if (i == PIN_LIMIT) { uiToast("!WiFi pins full"); return; }
  }
  char previous[sizeof pinnedNames[0]];
  memcpy(previous, pinnedNames[i], sizeof previous);
  memset(pinnedNames[i], 0, sizeof pinnedNames[i]);
  if (!removing) snprintf(pinnedNames[i], sizeof pinnedNames[i], "%s", detail.ssid);
  Preferences prefs;
  if (!prefs.begin("sb3", false) || prefs.putBytes("wifiPins", pinnedNames, sizeof pinnedNames) != sizeof pinnedNames) {
    memcpy(pinnedNames[i], previous, sizeof previous);
    uiToast("!Could not save WiFi pins");
    return;
  }
  memset(pinnedSignal[i], 0, sizeof pinnedSignal[i]);
  if (!removing) pinnedSignal[i][PIN_HISTORY - 1] = detail.rssi;
  refreshGroups();
  for (int n = 0; n < groupN; ++n)
    if (!strcmp(wifiAp(groups[n].rep).ssid, detail.ssid)) { sel = n; break; }
  uiToast(removing ? "WiFi network unpinned" : "WiFi network pinned");
}

void refreshGroups() {
  groupN = groupWifiSsids(wifiAp, wifiApCount(), groups);
  int pinned = 0;
  for (int i = 0; i < groupN; ++i) {
    if (pinIndex(wifiAp(groups[i].rep).ssid) < 0) continue;
    std::rotate(groups + pinned, groups + i, groups + i + 1);
    ++pinned;
  }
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
  loadPins();
  refreshGroups();
  wifiRadioOn();
  wifiScanStart();
}

void scanExit() { wifiRadioOff(); }

void listRow(int i, kit::Row &r) {
  static char facts[48], vendor[64];
  const SsidGroup &group = groups[i];
  const WifiAp &a = wifiAp(group.rep);
  char channels[24];
  formatWifiChannels(group.channels, channels);
  r.bars = (int8_t)wifiBars(a.rssi);
  r.label = ssidOr(a);
  r.trail = kit::TR_CHEVRON;
  snprintf(facts, sizeof facts, "Ch %s  |  %d dBm", channels, a.rssi);
  r.sub = macVendor(a.bssid);
  if (pinIndex(a.ssid) >= 0) {
    snprintf(vendor, sizeof vendor, "Pinned | %s", r.sub);
    r.sub = vendor;
  }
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
  const int pin = pinIndex(detail.ssid);
  kit::header(ssidOr(detail), !detail.ssid[0] ? "Hidden access point" :
      pin >= 0 ? "Pinned  |  Hold knob to unpin" : "Hold knob to pin network");
  static const char *const keys[] = {"BSSID", "Vendor", "Channels", "Signal", "Quality", "Security", "Band"};
  char bssid[18], signal[16], quality[8];
  char channels[24];
  formatWifiChannels(detailChMask, channels);
  wifiFormatBssid(detail.bssid, bssid);
  snprintf(signal, sizeof signal, "%d dBm", detail.rssi);
  snprintf(quality, sizeof quality, "%d%%", wifiQuality(detail.rssi));
  const char *const values[] = {bssid, macVendor(detail.bssid), channels, signal, quality,
                               wifiAuthName(detail.auth), "2.4 GHz"};
  int y = kit::infoTable(kit::contentTop(), keys, values, pin >= 0 ? 6 : 7, 1);
  if (pin >= 0) {
    const auto &p = kit::pal();
    rd::text(kit::fSmall(), 16, y + 3, "Signal across last 16 scans", p.text2);
    constexpr int x = 16, w = W - 32, height = 23;
    const int plotY = y + 23;
    rd::fillRect(x, plotY + height, w, 1, p.line);
    int prevY = 0;
    for (int i = 0; i < PIN_HISTORY; ++i) {
      const int dbm = pinnedSignal[pin][i];
      const int px = x + i * (w - 1) / (PIN_HISTORY - 1);
      const int py = plotY + (-30 - constrain(dbm, -100, -30)) * height / 70;
      if (dbm && i && pinnedSignal[pin][i - 1])
        rd::line(x + (i - 1) * (w - 1) / (PIN_HISTORY - 1), prevY, px, py, kit::ink());
      else if (dbm) rd::fillCircle(px, py, 1.5f, kit::ink());
      prevY = py;
    }
    y += 52;
  }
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
  if (fullScanFinished) {
    // Hold the highlighted network across the RSSI re-sort: capture its identity
    // (SSID, or BSSID for hidden networks) and the screen row, then restore both
    // after the list is rebuilt so the selection stays on the same network.
    char selSsid[sizeof(WifiAp::ssid)] = {0};
    uint8_t selBssid[6] = {0};
    const bool track = view == View::List && groupN > 0 && sel < groupN;
    const int rowOff = sel - top;
    if (track) {
      const WifiAp &a = wifiAp(groups[sel].rep);
      memcpy(selSsid, a.ssid, sizeof selSsid);
      memcpy(selBssid, a.bssid, 6);
    }
    refreshGroups();
    updatePinHistory();
    if (track) {
      for (int i = 0; i < groupN; ++i) {
        const WifiAp &a = wifiAp(groups[i].rep);
        if (selSsid[0] ? !strcmp(a.ssid, selSsid) : !memcmp(a.bssid, selBssid, 6)) {
          sel = i;
          top = constrain(i - rowOff, 0, max(0, groupN - 1));
          break;
        }
      }
    }
    if (view == View::Detail && detail.ssid[0]) {
      for (int i = 0; i < groupN; ++i) {
        const auto &group = groups[i];
        if (strcmp(wifiAp(group.rep).ssid, detail.ssid)) continue;
        detail = wifiAp(group.rep);
        detailChMask = group.channels;
        break;
      }
    }
  }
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
    view = View::Detail;
  }
}

// Long-press actions (knob held = save to SD, BOOT held = rescan).
void scanHold(int which) {
  if (view == View::Detail) {
    if (which == 0) togglePin();
    else wifiScanStart();
    return;
  }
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
enum class ChannelView { Graph, Waterfall, Comparison, Detail };
ChannelView channelView, comparisonReturn;
uint32_t lastChanScan, lastChanDraw, chanBaseline;
bool chanHasScan;
int channelSelected, channelTop;

void startChannelGraph() {
  channelView = ChannelView::Graph;
  wifiRadioOn();
  wifiScanStart();
  lastChanScan = millis();
}

void chanEnter() {
  chanBaseline = wifiScansDone();
  chanHasScan = false;
  channelSelected = 1;
  channelTop = 0;
  startChannelGraph();
}

void chanExit() {
  if (channelView == ChannelView::Graph) wifiRadioOff();
  else sniffStop();
}

void startPassiveChannels() {
  wifiRadioOff();
  sniffSetChannel(0);
  sniffStart(true, true);
  channelSelected = constrain(channelSelected, sniffChannels().first, sniffChannels().last);
  lastChanDraw = millis();
}

void chanSelect() {
  switch (channelView) {
    case ChannelView::Graph:
      startPassiveChannels();
      channelView = ChannelView::Waterfall;
      break;
    case ChannelView::Waterfall:
      sniffStop();
      startChannelGraph();
      break;
    case ChannelView::Comparison: channelView = ChannelView::Detail; break;
    case ChannelView::Detail: channelView = ChannelView::Comparison; break;
  }
}

void saveChannelSnapshot();

void chanHold(int which) {
  if (which != 0) return;
  if (channelView == ChannelView::Comparison || channelView == ChannelView::Detail) {
    saveChannelSnapshot();
    return;
  }
  comparisonReturn = channelView;
  if (channelView == ChannelView::Graph) startPassiveChannels();
  channelView = ChannelView::Comparison;
  channelTop = 0;
}

void chanMove(int steps) {
  if (channelView != ChannelView::Comparison && channelView != ChannelView::Detail) return;
  const auto range = sniffChannels();
  channelSelected = constrain(channelSelected + steps, range.first, range.last);
}

bool chanBack() {
  if (channelView == ChannelView::Detail) {
    channelView = ChannelView::Comparison;
    return true;
  }
  if (channelView != ChannelView::Comparison) return false;
  if (comparisonReturn == ChannelView::Graph) {
    sniffStop();
    startChannelGraph();
  } else {
    channelView = comparisonReturn;
  }
  return true;
}

bool chanTick() {
  if (channelView != ChannelView::Graph) {
    sniffPoll();
    const uint32_t now = millis();
    const uint32_t interval = channelView == ChannelView::Waterfall ? 65 : 400;
    if (now - lastChanDraw < interval) return false;
    lastChanDraw = now;
    return true;
  }
  const WifiScanState state = wifiScanPoll();
  if (state == WifiScanState::Idle && millis() - lastChanScan > 4000) {
    wifiScanStart();
    lastChanScan = millis();
  }
  if (state == WifiScanState::Done) {
    chanHasScan = wifiScansDone() != chanBaseline;
    return true;
  }
  return !chanHasScan && animTick();
}

struct OverlapStats {
  int onChannel, nearby;
  const SniffAp *strongest[3];
};
OverlapStats overlapStats[WIFI_MAX_CHANNEL + 1];
WifiChannelObservation channelObservation[WIFI_MAX_CHANNEL + 1];

int channelMHz(int channel) { return channel == 14 ? 2484 : 2407 + 5 * channel; }

void collectChannelStats() {
  sniffChannelObservations(channelObservation);
  memset(overlapStats, 0, sizeof overlapStats);
  const auto range = sniffChannels();
  const uint32_t now = millis();
  for (int i = 0; i < sniffApCount(); ++i) {
    const SniffAp &ap = sniffApAt(i);
    if (!range.contains(ap.channel) || now - ap.lastMs >= WIFI_OBSERVATION_MS) continue;
    const int freq = channelMHz(ap.channel);
    for (int ch = range.first; ch <= range.last; ++ch) {
      if (abs(channelMHz(ch) - freq) >= 22) continue;
      auto &stats = overlapStats[ch];
      if (ch == ap.channel) ++stats.onChannel;
      else ++stats.nearby;
      for (int pos = 0; pos < 3; ++pos) {
        if (stats.strongest[pos] && ap.rssi <= stats.strongest[pos]->rssi) continue;
        for (int next = 2; next > pos; --next) stats.strongest[next] = stats.strongest[next - 1];
        stats.strongest[pos] = &ap;
        break;
      }
    }
  }
}

void saveChannelSnapshot() {
  collectChannelStats();
  RadioSnapshot result{};
  result.kind = RadioKind::Wifi;
  for (int ch = 1; ch <= WIFI_MAX_CHANNEL; ++ch) {
    const auto &sample = channelObservation[ch];
    result.channels[ch] = {sample.frames, sample.listenMs};
    result.reports += sample.frames;
    const auto &stats = overlapStats[ch];
    result.devices += stats.onChannel;
    if (stats.strongest[0] && (!result.strongestDbm || stats.strongest[0]->rssi > result.strongestDbm))
      result.strongestDbm = stats.strongest[0]->rssi;
  }
  char msg[44];
  saveRadioSnapshot(result, msg, sizeof msg);
  uiToast(msg, ICON_SD);
}

void observedRate(int ch, char *buf, size_t size) {
  const auto &sample = channelObservation[ch];
  if (!sample.listenMs) { snprintf(buf, size, "Sampling"); return; }
  const auto rate = snapshotRate({sample.frames, sample.listenMs});
  snprintf(buf, size, "%lu fr/s", static_cast<unsigned long>(rate));
}

void comparisonRow(int index, kit::Row &row) {
  static char label[24], counts[32], rate[20];
  const int ch = sniffChannels().first + index;
  const auto &stats = overlapStats[ch];
  snprintf(label, sizeof label, "Channel %d", ch);
  snprintf(counts, sizeof counts, "%d on ch / %d overlap", stats.onChannel, stats.nearby);
  observedRate(ch, rate, sizeof rate);
  row.label = label;
  row.sub = counts;
  row.subValue = rate;
  row.trail = kit::TR_CHEVRON;
}

void channelDetail() {
  const int ch = channelSelected;
  const auto &stats = overlapStats[ch];
  const auto &sample = channelObservation[ch];
  const auto &p = kit::pal();
  char title[24];
  snprintf(title, sizeof title, "Channel %d", ch);
  kit::header(title, "Last 60 s  |  20 MHz overlap estimate");
  static const char *const keys[] = {"Observed WiFi rate", "Listening time", "On-channel APs", "Overlapping APs"};
  char values[4][28];
  observedRate(ch, values[0], sizeof values[0]);
  snprintf(values[1], sizeof values[1], "%.1f s", sample.listenMs / 1000.f);
  snprintf(values[2], sizeof values[2], "%d", stats.onChannel);
  snprintf(values[3], sizeof values[3], "%d", stats.nearby);
  const int y = kit::infoTable(kit::contentTop(), keys, values, 4, 0);
  rd::text(kit::fBody(), 16, y + 10, "Strongest nearby APs", p.text);
  if (!stats.strongest[0]) rd::text(kit::fSmall(), 16, y + 39, "Waiting for beacons", p.text2);
  for (int i = 0; i < 3 && stats.strongest[i]; ++i) {
    const auto &ap = *stats.strongest[i];
    char apName[36], facts[32];
    snprintf(facts, sizeof facts, "Ch %d  %d dBm", ap.channel, ap.rssi);
    rd::text(kit::fSmall(), 16, y + 38 + 26 * i, kit::fit(kit::fSmall(),
        ap.ssid[0] ? ap.ssid : "Hidden network", W - 153, apName, sizeof apName), p.text2);
    rd::textRight(FONT_MONO, W - 16, y + 38 + 26 * i, facts, p.text);
  }
  kit::footer("channel", "compare", true);
}

void drawChannelComparison() {
  collectChannelStats();
  if (channelView == ChannelView::Detail) { channelDetail(); return; }
  const auto range = sniffChannels();
  kit::header("Channel comparison", "60 s RX history  |  Hold knob to save");
  kit::list(channelSelected - range.first, channelTop, range.last - range.first + 1, comparisonRow);
  kit::footer("channel", "details", true);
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
  if (channelView == ChannelView::Comparison || channelView == ChannelView::Detail) {
    drawChannelComparison();
    return;
  }
  if (channelView == ChannelView::Waterfall) {
    char sub[40];
    const WifiChannelRange channels = sniffChannels();
    snprintf(sub, sizeof sub, "Ch %d-%d  |  Rx %d  |  Hold to compare", channels.first, channels.last, sniffChannel());
    kit::header("Channels", sub);
    drawWifiWaterfall(kit::contentTop(), kit::contentBottom() - kit::contentTop() - 9);
    kit::footer(nullptr, "channel graph", true);
    return;
  }
  const kit::Pal &p = kit::pal();
  char sub[40];
  if (!chanHasScan) {
    kit::header("Channels", "2.4 GHz  |  Hold knob to compare");
    scanRangeText(sub, sizeof sub);
    kit::message(ICON_RADIO, dotsText("Scanning"), sub, kit::ink());
    kit::footer(nullptr, "waterfall", true);
    return;
  }
  const WifiChannelRange channels = wifiScanChannels();
  snprintf(sub, sizeof sub, "%d APs  |  Ch %d-%d  |  Hold to compare", wifiApCount(), channels.first, channels.last);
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
const AppSpec WIFI_CHANNELS_APP = {chanEnter, chanExit, chanDraw, chanTick, chanMove, chanSelect, chanBack,
                                   [] { return true; }, chanHold};
