#include <Arduino.h>
#include "apps.h"
#include "radio_checks.h"
#include "ui_kit.h"
#include "wifi_waterfall.h"
#include <esp_heap_caps.h>

namespace {
using namespace rx24;
enum View { Spectrum, Noise, Bands, Packets };
View view;
constexpr int rows = 72;
uint16_t hits[channels], samples[channels];
uint8_t history[rows][channels], mean[rows], peak[rows];
int head, frames, selected, family, receivers;
uint32_t updated;
WaterfallHistory wf{};
uint8_t persistence[channels];

// The V2 test format has a sender radio number, not a device address.
// Store parsed metadata only. Identical copies share one list entry.
struct Packet {
  uint64_t id; // low 32 bits: sequence, high 32 bits: sender uptime
  uint32_t seen;
  uint16_t copies;
  uint8_t channel, source, mode, radios;
};
constexpr int capacity = 128;
Packet packets[capacity], detail;
int newest, packetCount, packetIndex, packetTop;
uint32_t totalPackets;
enum Page { List, Tune, Detail };
Page page;

Packet &packetAt(int index) {
  return packets[(newest + capacity - index) % capacity];
}

void recordPacket(int radio, uint8_t source, uint8_t mode, uint64_t id) {
  const uint32_t now = millis();
  for (int j = 0; j < packetCount; ++j) {
    auto &pkt = packetAt(j);
    if (now - pkt.seen >= 1000) break;
    if (pkt.id != id || pkt.channel != selected || pkt.source != source || pkt.mode != mode) continue;
    pkt.radios |= 1 << radio;
    if (pkt.copies < 65535) ++pkt.copies;
    if (page == Detail && detail.seen == pkt.seen && detail.id == id &&
        detail.channel == selected && detail.source == source && detail.mode == mode) detail = pkt;
    return;
  }
  // Follow new packets at the top. Keep a scrolled selection pinned.
  if (packetIndex || page == Detail) packetIndex = min(capacity - 1, packetIndex + 1);
  newest = (newest + 1) % capacity;
  packets[newest] = {id, now, 0, uint8_t(selected), source, mode, uint8_t(1 << radio)};
  packetCount = min(capacity, packetCount + 1);
  ++totalPackets;
}

void clearPackets() {
  packetCount = packetIndex = packetTop = totalPackets = newest = 0;
  page = List;
}

const char *modeName(uint8_t mode) {
  switch (mode) {
    case 0: return "Idle";
    case 1: return "Scanner";
    case 2: return "Noise";
    case 3: return "Radio test";
    case 4: return "Protocol";
    default: return "Other";
  }
}

void pushWaterfall() {
  if (!wf.rows) return;
  // V2 activity scale. Decay affects only the color, never measured counts.
  for (int c = 0; c < channels; ++c) {
    const int intensity = min(255, int(history[head][c]) * 255 / 25);
    persistence[c] = max(intensity, persistence[c] * 3 / 4);
  }
  auto &line = wf.rows[wf.head];
  for (int x = 0; x < WATERFALL_WIDTH; ++x) {
    const int pos = x * (channels - 1) * 256 / (WATERFALL_WIDTH - 1);
    const int a = pos >> 8, b = min(a + 1, channels - 1), t = pos & 255;
    line[x] = (persistence[a] * (256 - t) + persistence[b] * t) >> 8;
  }
  wf.head = (wf.head + 1) % WATERFALL_ROWS;
  wf.count = min(wf.count + 1, WATERFALL_ROWS);
}
bool paused, expanded;

void begin(View v) {
  view = v;
  selected = v == Packets ? 76 : 37;
  family = head = frames = 0;
  paused = expanded = false;
  memset(history, 0, sizeof history);
  memset(mean, 0, sizeof mean);
  memset(peak, 0, sizeof peak);
  memset(hits, 0, sizeof hits);
  memset(samples, 0, sizeof samples);
  clearPackets();
  if ((v == Spectrum || v == Noise) && !wf.rows)
    wf.rows = static_cast<uint8_t (*)[WATERFALL_WIDTH]>(
        heap_caps_malloc(WATERFALL_WIDTH * WATERFALL_ROWS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  wf.count = wf.head = 0;
  memset(persistence, 0, sizeof persistence);
  receivers = start(view == Packets, selected);
  updated = millis();
}

bool tick() {
  if (!receivers || paused) return false;
  if (view == Packets) {
    pollPackets(selected, recordPacket);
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
  if (view != Bands) pushWaterfall();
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
  if (view == Packets && page != Tune) {
    if (packetCount) {
      packetIndex = constrain(packetIndex + steps, 0, packetCount - 1);
      if (page == Detail) detail = packetAt(packetIndex);
    }
    return;
  }
  const int next = constrain(selected + steps, 0, channels - 1);
  if (next == selected) return;
  selected = next;
  if (view == Packets) receivers = start(true, selected);
}

void press() {
  if (!receivers) { begin(view); return; }
  if (view == Packets) {
    if (page != List) page = List;
    else if (!packetCount) page = Tune;
    else { detail = packetAt(packetIndex); page = Detail; }
    return;
  }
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
void waterfall(int y) {
  const auto axis = drawWaterfall(wf, y, 434 - y, "Waterfall", "Listening...");
  for (int i = 0; i <= 5; ++i) {
    char text[8];
    snprintf(text, sizeof text, "%d", 2400 + i * 25);
    const int x = axis.x + (axis.width - 1) * i / 5;
    const int w = rd::textWidth(FONT_MONO, text);
    rd::text(FONT_MONO, constrain(x - w / 2, axis.x, axis.x + axis.width - w),
             axis.y + 1, text, kit::pal().text2);
  }
  if (view == Spectrum) {
    const int x = axis.x + selected * (axis.width - 1) / (channels - 1);
    rd::line(x, y + 33, x, axis.y - 2, rd::hex(0xFFFFFF), 90);
  }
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
  if (expanded) { waterfall(132); return; }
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
  waterfall(238);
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

void packetRow(int i, kit::Row &r) {
  static char label[42], sub[56], value[20];
  const Packet &pkt = packetAt(i);
  snprintf(label, sizeof label, "SBT2 %s", modeName(pkt.mode));
  snprintf(sub, sizeof sub, "From V2 R%u / CH %u / #%lu", unsigned(pkt.source),
           unsigned(pkt.channel), (unsigned long)uint32_t(pkt.id));
  snprintf(value, sizeof value, "%lus", (unsigned long)((millis() - pkt.seen) / 1000));
  r.label = label;
  r.sub = sub;
  r.subValue = value;
  r.trail = kit::TR_CHEVRON;
}

void drawPackets() {
  char sub[56];
  if (page == Detail) {
    const Packet &d = detail;
    snprintf(sub, sizeof sub, "SBT2 / %s / Mode %u", modeName(d.mode), unsigned(d.mode));
    kit::header("Packet details", sub);
    const char *labels[] = {"Type", "Source radio", "Device ID", "Frequency",
                            "Sequence", "Sender uptime", "Received by", "Extra copies", "First seen"};
    char v[9][28] = {};
    snprintf(v[0], 28, "V2 test / 16 B");
    snprintf(v[1], 28, "V2 radio %u", unsigned(d.source));
    snprintf(v[2], 28, "Not in frame");
    snprintf(v[3], 28, "CH %u / %u MHz", unsigned(d.channel), 2400u + d.channel);
    snprintf(v[4], 28, "%lu", (unsigned long)uint32_t(d.id));
    snprintf(v[5], 28, "%lu ms", (unsigned long)(d.id >> 32));
    snprintf(v[6], 28, "%s%s%s", d.radios & 1 ? "RX1 " : "", d.radios & 2 ? "RX2 " : "", d.radios & 4 ? "RX3" : "");
    snprintf(v[7], 28, "%u", unsigned(d.copies));
    snprintf(v[8], 28, "%lu s ago", (unsigned long)((millis() - d.seen) / 1000));
    kit::infoTable(106, labels, v, 9, 1);
    kit::footer("packet", "list", true);
    return;
  }
  snprintf(sub, sizeof sub, "CH %d / %d RX / %lu unique", selected, receivers, (unsigned long)totalPackets);
  kit::header("Packet analyzer", sub);
  if (page == Tune) {
    char channel[32];
    snprintf(channel, sizeof channel, "CH %d / %d MHz", selected, 2400 + selected);
    kit::message(ICON_RADIO, channel, "Listening for V2 test frames", kit::ink());
    kit::footer("channel", "list", true);
    return;
  }
  if (packetCount) {
    kit::list(packetIndex, packetTop, packetCount, packetRow);
    kit::footer("move", "details", true);
  } else {
    kit::message(ICON_RADIO, "Listening", "Waiting for V2 SBT2 test packets", kit::ink());
    kit::footer(nullptr, "channel", true);
  }
}

void draw() {
  if (view == Packets && receivers) { drawPackets(); return; }
  const char *titles[] = {"Spectrum scanner", "Noise analyzer", "Channel activity", "Packet analyzer"};
  char sub[48];
  snprintf(sub, sizeof sub, "%d RX  /  %s", receivers, paused ? "Paused" :
           view == Packets ? "V2 test frames only" : "Energy detector");
  kit::header(titles[view], sub);
  if (!receivers) {
    kit::message(ICON_RADIO, "No receivers", "Check Settings / Radios", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  if (view == Bands) bands();
  else graphs();
  kit::footer(view == Noise ? nullptr : view == Bands ? "band" : "channel",
              view == Spectrum ? (expanded ? "split" : "expand") :
              paused ? "resume" : "pause", true);
}
bool awake() { return receivers && !paused; }
}
const AppSpec RF_SPECTRUM_APP = {[] { begin(Spectrum); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_NOISE_APP = {[] { begin(Noise); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_BANDS_APP = {[] { begin(Bands); }, rx24::stop, draw, tick, move, press, nullptr, awake};
const AppSpec RF_PACKETS_APP = {[] { begin(Packets); }, rx24::stop, draw, tick, move, press,
    [] { if (page == List) return false; page = List; return true; },
    awake, [](int which) {
      if (which == 1) { clearPackets(); uiSystemNotice("List cleared"); }
      else if (receivers) page = page == Tune ? List : Tune;
    }};
