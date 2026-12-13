#include <Arduino.h>
#include <SD.h>
#include "storage.h"
#include "apps.h"
#include "radio_checks.h"
#include "mac_vendor.h"
#include "ui_kit.h"
#include "wifi_waterfall.h"
#include <esp_heap_caps.h>

namespace {
using namespace rx24;
enum View { Spectrum, Noise, Bands, Activity };
View view;
constexpr int rows = 72;
uint16_t hits[channels], samples[channels];
uint8_t history[rows][channels], mean[rows], peak[rows];
int head, frames, selected, family, receivers;
uint32_t updated;
WaterfallHistory wf{};
uint8_t persistence[channels];

// One group per MHz, kept in discovery order so the selection never jumps.
struct ActivityStats {
  uint32_t first, last, burstStart, bursts, hits, samples;
  uint8_t radios;
};
ActivityStats stats[channels];
uint8_t order[channels];
int found, indexNow, listTop;
bool details;
constexpr uint32_t burstGapMs = 100;

void noteHit(int ch, int radio, uint32_t now) {
  auto &g = stats[ch];
  if (!g.bursts) {
    order[found++] = ch;
    g.first = now;
  }
  if (!g.bursts || now - g.last >= burstGapMs) {
    ++g.bursts;
    g.burstStart = now;
  }
  g.last = now;
  g.radios |= 1 << radio;
}

void clearActivity() {
  memset(stats, 0, sizeof stats);
  found = indexNow = listTop = 0;
  details = false;
  head = frames = 0;
  memset(hits, 0, sizeof hits);
  memset(samples, 0, sizeof samples);
  memset(history, 0, sizeof history);
  updated = millis();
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
  selected = 37;
  family = 0;
  paused = expanded = false;
  clearActivity();
  if ((v == Spectrum || v == Noise) && !wf.rows)
    wf.rows = static_cast<uint8_t (*)[WATERFALL_WIDTH]>(
        heap_caps_malloc(WATERFALL_WIDTH * WATERFALL_ROWS, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  wf.count = wf.head = 0;
  memset(persistence, 0, sizeof persistence);
  receivers = start();
  updated = millis();
}

bool tick() {
  if (!receivers || paused) return false;
  sample(hits, samples, view == Activity ? noteHit : nullptr);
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
    if (view == Activity) {
      stats[ch].hits += hits[ch];
      stats[ch].samples += n;
    }
    total += hits[ch];
    checks += n;
    samples[ch] = hits[ch] = 0;
  }
  if (view == Spectrum || view == Noise) pushWaterfall();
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
  if (view == Activity) {
    if (found) indexNow = constrain(indexNow + steps, 0, found - 1);
    return;
  }
  selected = constrain(selected + steps, 0, channels - 1);
}

void press() {
  if (!receivers) { begin(view); return; }
  if (view == Activity) {
    if (found) details = !details;
    return;
  }
  if (view == Spectrum) { expanded = !expanded; return; }
  paused = !paused;
  if (paused) stop();
  else { receivers = start(); updated = millis(); }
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
    char label[16], value[12];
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

void hitRate(char *out, size_t size, const ActivityStats &g) {
  const unsigned tenths = g.samples ? (uint64_t(g.hits) * 1000 + g.samples / 2) / g.samples : 0;
  if (!tenths && g.hits) snprintf(out, size, "<0.1%%");
  else snprintf(out, size, "%u.%u%%", tenths / 10, tenths % 10);
}

void activityRow(int i, kit::Row &r) {
  static char label[32], sub[48], value[16];
  const int ch = order[i];
  const auto &g = stats[ch];
  snprintf(label, sizeof label, "%d MHz   /   CH %d", 2400 + ch, ch);
  const uint32_t age = (millis() - g.last) / 1000;
  snprintf(sub, sizeof sub, "%lu burst%s / %lus ago", (unsigned long)g.bursts,
           g.bursts == 1 ? "" : "s", (unsigned long)age);
  hitRate(value, sizeof value, g);
  r.label = label;
  r.sub = sub;
  r.subValue = value;
  r.bars = history[head][ch] ? min(4, 1 + history[head][ch] / 10) : 0;
  r.trail = kit::TR_CHEVRON;
}

void drawActivity() {
  char label[48], sub[56];
  if (!details || !found) {
    snprintf(sub, sizeof sub, "%d RX  /  %d active frequencies", receivers, found);
    kit::header("Activity analyzer", sub);
    if (found) kit::list(indexNow, listTop, found, activityRow);
    else kit::message(ICON_RADIO, "Sweeping", "2400 to 2525 MHz", kit::ink());
    kit::footer(found ? "move" : nullptr, found ? "details" : nullptr, true);
    return;
  }
  const int ch = order[indexNow];
  const auto &g = stats[ch];
  const auto &p = kit::pal();
  snprintf(label, sizeof label, "%d MHz", 2400 + ch);
  snprintf(sub, sizeof sub, "Channel %d  /  %d of %d frequencies", ch, indexNow + 1, found);
  kit::header(label, sub);
  rd::fillRoundRect(12, 104, 296, 105, 10, p.surf);
  rd::text(small(), 24, 113, "Live hit rate", p.text2);
  snprintf(label, sizeof label, "%u%%", unsigned(history[head][ch]));
  rd::textRight(small(), 296, 113, label, kit::ink());
  for (int i = 0; i < 3; ++i) rd::fillRect(24, 136 + 30 * i, 272, 1, p.line);
  for (int age = 0; age < frames; ++age) {
    int pct = history[(head + rows - age) % rows][ch];
    if (!pct) continue;
    const int h = (pct * 60 + 99) / 100;
    rd::fillRect(293 - age * 269 / (rows - 1), 196 - h, 3, h, heat(pct));
  }
  const char *labels[] = {"Session hit rate", "Bursts", "Last span", "First seen", "Last seen", "Heard by"};
  char v[6][28] = {};
  hitRate(v[0], sizeof v[0], g);
  snprintf(v[1], 28, "%lu", (unsigned long)g.bursts);
  if (g.last == g.burstStart) snprintf(v[2], 28, "Single hit");
  else snprintf(v[2], 28, "%lu ms", (unsigned long)(g.last - g.burstStart));
  const uint32_t now = millis();
  snprintf(v[3], 28, "%lu s ago", (unsigned long)((now - g.first) / 1000));
  snprintf(v[4], 28, "%lu s ago", (unsigned long)((now - g.last) / 1000));
  snprintf(v[5], 28, "%s%s%s", g.radios & 1 ? "RX1 " : "", g.radios & 2 ? "RX2 " : "", g.radios & 4 ? "RX3" : "");
  kit::infoTable(219, labels, v, 6, 0);
  kit::footer("channel", "list", true);
}

void draw() {
  if (view == Activity && receivers) { drawActivity(); return; }
  const char *titles[] = {"Spectrum scanner", "Noise analyzer", "Channel activity", "Activity analyzer"};
  char sub[48];
  snprintf(sub, sizeof sub, "%d RX  /  %s", receivers, paused ? "Paused" : "Energy detector");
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
const AppSpec RF_ACTIVITY_APP = {[] { begin(Activity); }, rx24::stop, draw, tick, move, press,
    [] { if (!details) return false; details = false; return true; },
    awake, [](int which) {
      if (!which) { clearActivity(); uiSystemNotice("List cleared"); }
    }};


namespace packetFeed {
constexpr int capacity = 1024;
constexpr char path[] = "/nrf24/captures/packets.csv";
constexpr char csvHeader[] = "time_ms,address,channel,rate,pid,length,receiver,payload";
struct Packet {
  uint32_t time;
  uint16_t copies;
  uint8_t channel, rate, pid, length, mask;
  uint8_t addr[5];
  uint8_t data[23];
};
struct Feed {
  Packet entries[capacity];
  int head, size, cursor, top;
  uint32_t total;
  Packet &at(int offset) { return entries[(head + capacity - offset) % capacity]; }

  void add(const Packet &p, bool pinned, bool counts) {
    for (int n = 0; n < size; ++n) {
      auto &q = at(n);
      if (p.time - q.time >= 1000) break;
      if (q.channel != p.channel || q.rate != p.rate || q.pid != p.pid ||
          q.length != p.length || memcmp(q.addr, p.addr, 5) ||
          memcmp(q.data, p.data, p.length)) continue;
      q.mask |= p.mask;
      if (q.copies < 65535) ++q.copies;
      return;
    }
    // Pinned (scrolled away from the newest, or a detail is open): keep the
    // highlighted item in the same spot by scrolling the viewport in step with
    // the cursor. At the live edge (cursor 0) we follow new packets as normal.
    // Only shift for packets that are actually shown: a packet filtered out of
    // the view must not walk the highlight down (counts == matches(p)).
    if (size && counts && (cursor || pinned)) {
      cursor = min(cursor + 1, capacity - 1);
      top = min(top + 1, capacity - 1);
    }
    head = (head + 1) % capacity;
    entries[head] = p;
    size = min(capacity, size + 1);
    ++total;
  }
};

Feed *live, *imported;
Packet detail;
bool viewingSD, inDetail, changed;
bool focused;          // filter to a single device address
uint8_t focusAddr[5];
uint32_t began, lastDraw;
int online;

Feed *newFeed() {
  return static_cast<Feed *>(heap_caps_calloc(1, sizeof(Feed), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}
Feed *current() { return viewingSD ? imported : live; }

// Best-effort vendor from the address OUI. ESB addresses are not guaranteed to
// be IEEE OUIs, so this is informational; returns nullptr when unknown.
const char *vendorName(const uint8_t *a) {
  uint8_t m[6] = {a[0], a[1], a[2], a[3], a[4], 0};
  const char *v = macVendor(m);
  return (v && *v && strcmp(v, "Unknown")) ? v : nullptr;
}

bool matches(const Packet &p) { return !focused || !memcmp(p.addr, focusAddr, 5); }
int visibleCount(Feed *f) {
  if (!f) return 0;
  if (!focused) return f->size;
  int n = 0;
  for (int i = 0; i < f->size; ++i) if (matches(f->at(i))) ++n;
  return n;
}
// Map a display row (after filtering) to the feed offset, or -1.
int visibleOffset(Feed *f, int displayIndex) {
  if (!focused) return displayIndex;
  int n = 0;
  for (int i = 0; i < f->size; ++i)
    if (matches(f->at(i))) { if (n == displayIndex) return i; ++n; }
  return -1;
}

void onFrame(const rx24::Frame &fr) {
  Packet p{};
  p.time = millis() - began;
  p.channel = fr.channel;
  p.rate = fr.rate;
  p.pid = fr.pid;
  p.length = fr.length > 23 ? 23 : fr.length;
  p.mask = 1 << fr.radio;
  memcpy(p.addr, fr.addr, 5);
  memcpy(p.data, fr.data, p.length);
  live->add(p, inDetail, matches(p));
  if (inDetail) {
    // Refresh the open detail if its frame got another copy (identity is stable).
    for (int i = 0; i < live->size; ++i) {
      const auto &q = live->at(i);
      if (q.time == detail.time && q.channel == detail.channel && q.pid == detail.pid &&
          q.length == detail.length && !memcmp(q.addr, detail.addr, 5)) { detail = q; break; }
    }
  }
  changed = true;
}

// Strict, unquoted metadata only. Reject malformed files before changing views.
bool number(const char *s, uint32_t limit, uint32_t &out) {
  if (!*s) return false;
  out = 0;
  for (; *s; ++s) {
    if (*s < '0' || *s > '9') return false;
    unsigned digit = *s - '0';
    if (digit > limit || out > (limit - digit) / 10) return false;
    out = out * 10 + digit;
  }
  return true;
}

bool hexByte(const char *s, uint8_t &out) {
  auto nibble = [](char c, uint8_t &v) {
    if (c >= '0' && c <= '9') v = c - '0';
    else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
    else return false;
    return true;
  };
  uint8_t hi, lo;
  if (!nibble(s[0], hi) || !nibble(s[1], lo)) return false;
  out = (hi << 4) | lo;
  return true;
}

bool parseRow(char *line, Packet &p) {
  char *field[8] = {line};
  for (int i = 1; i < 8; ++i) {
    char *comma = strchr(field[i-1], ',');
    if (!comma) return false;
    *comma = 0;
    field[i] = comma + 1;
  }
  uint32_t ch, rate, pid, len, rx;
  if (!number(field[0], UINT32_MAX, p.time) || strlen(field[1]) != 10 ||
      !number(field[2], 125, ch) || !number(field[3], 2, rate) || rate < 1 ||
      !number(field[4], 3, pid) || !number(field[5], 23, len) ||
      !number(field[6], 3, rx) || !rx || strlen(field[7]) != len * 2) return false;
  for (int b = 0; b < 5; ++b)
    if (!hexByte(field[1] + b * 2, p.addr[b])) return false;
  for (uint32_t b = 0; b < len; ++b)
    if (!hexByte(field[7] + b * 2, p.data[b])) return false;
  p.channel = ch;
  p.rate = rate;
  p.pid = pid;
  p.length = len;
  p.mask = 1 << (rx - 1);
  return true;
}

bool readLog(File &file, Feed &out) {
  const size_t bytes = file.size();
  if (!bytes || bytes > 65536) return false;
  char line[112];
  unsigned len = 0;
  bool header = true;
  uint32_t previous = 0;
  for (size_t pos = 0; pos <= bytes; ++pos) {
    const int c = pos == bytes ? '\n' : file.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (c < 32 || c > 126 || len >= sizeof line - 1) return false;
      line[len++] = char(c);
      continue;
    }
    if (!len) continue;
    line[len] = 0;
    len = 0;
    if (header) {
      if (strcmp(line, csvHeader)) return false;
      header = false;
    } else {
      Packet p{};
      if (!parseRow(line, p) || p.time < previous) return false;
      previous = p.time;
      out.add(p, false, true);
    }
  }
  return out.size > 0;
}

void openLive() {
  viewingSD = inDetail = focused = false;
  online = live ? rx24::startSniffer() : 0;
  lastDraw = millis();
  changed = true;
}
void enter() {
  live = newFeed();
  began = millis();
  openLive();
}
void leave() {
  rx24::stop();
  heap_caps_free(live);
  heap_caps_free(imported);
  live = imported = nullptr;
}
void toggleLog() {
  if (viewingSD) {
    heap_caps_free(imported);
    imported = nullptr;
    openLive();
    return;
  }
  if (!storageInfo().mounted) { uiToast("!No SD card", ICON_SD); return; }
  File file = SD.open(path, FILE_READ);
  if (!file || file.isDirectory()) { uiToast("!Missing packets.csv", ICON_SD); return; }
  Feed *tmp = newFeed();
  if (!tmp) { uiToast("!No memory for import"); return; }
  const bool ok = readLog(file, *tmp);
  file.close();
  if (!ok) { heap_caps_free(tmp); uiToast("!Check CSV format and size", ICON_SD); return; }
  rx24::stop();
  imported = tmp;
  viewingSD = true;
  inDetail = focused = false;
  imported->cursor = imported->top = 0;
}

// --- SD capture save: CSV (re-importable) + PCAP (open in Wireshark) ---
void le32(File &f, uint32_t v) {
  uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  f.write(b, 4);
}
void le16(File &f, uint16_t v) {
  uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)};
  f.write(b, 2);
}
// libpcap global header, DLT_USER0 (147). Each record payload is an 8-byte
// pseudo-header [channel, rate, pid, addr0..4] followed by the real payload.
void pcapGlobal(File &f) {
  le32(f, 0xa1b2c3d4); le16(f, 2); le16(f, 4);
  le32(f, 0); le32(f, 0); le32(f, 65535); le32(f, 147);
}
void pcapRecord(File &f, const Packet &p) {
  const uint32_t len = 8u + p.length;
  le32(f, p.time / 1000); le32(f, (p.time % 1000) * 1000); le32(f, len); le32(f, len);
  uint8_t hdr[8] = {p.channel, p.rate, p.pid, p.addr[0], p.addr[1], p.addr[2], p.addr[3], p.addr[4]};
  f.write(hdr, 8);
  if (p.length) f.write(p.data, p.length);
}

void saveToSd() {
  Feed *f = current();
  if (!f || !visibleCount(f)) { uiToast("!Nothing to save", ICON_SD_X); return; }
  if (!storageInfo().mounted) { uiToast("!No SD card", ICON_SD_X); return; }
  if (!SD.exists("/nrf24")) SD.mkdir("/nrf24");
  if (!SD.exists("/nrf24/captures") && !SD.mkdir("/nrf24/captures")) {
    uiToast("!No captures folder", ICON_SD_X); return;
  }
  unsigned index = 1;
  char csvPath[48], pcapPath[48];
  for (; index <= 9999; ++index) {
    snprintf(csvPath, sizeof csvPath, "/nrf24/captures/capture_%04u.csv", index);
    snprintf(pcapPath, sizeof pcapPath, "/nrf24/captures/capture_%04u.pcap", index);
    if (!SD.exists(csvPath) && !SD.exists(pcapPath)) break;
    if (!(index % 32)) yield();
  }
  if (index > 9999) { uiToast("!Captures folder full", ICON_SD_X); return; }

  File csv = SD.open(csvPath, FILE_WRITE);
  if (!csv) { uiToast("!Can't write CSV", ICON_SD_X); return; }
  File pcap = SD.open(pcapPath, FILE_WRITE);
  if (!pcap) { csv.close(); SD.remove(csvPath); uiToast("!Can't write PCAP", ICON_SD_X); return; }
  csv.print(csvHeader); csv.print("\n");
  pcapGlobal(pcap);
  char line[128], hexbuf[48];
  int saved = 0;
  for (int n = f->size - 1; n >= 0; --n) { // oldest first = ascending time
    const auto &p = f->at(n);
    if (!matches(p)) continue;
    int pos = 0;
    for (int b = 0; b < p.length; ++b) pos += snprintf(hexbuf + pos, sizeof hexbuf - pos, "%02X", p.data[b]);
    hexbuf[pos] = 0;
    const int rx = p.mask & 1 ? 1 : p.mask & 2 ? 2 : 3;
    snprintf(line, sizeof line, "%lu,%02X%02X%02X%02X%02X,%u,%u,%u,%u,%u,%s\n",
             (unsigned long)p.time, p.addr[0], p.addr[1], p.addr[2], p.addr[3], p.addr[4],
             unsigned(p.channel), unsigned(p.rate), unsigned(p.pid), unsigned(p.length), rx, hexbuf);
    csv.print(line);
    pcapRecord(pcap, p);
    ++saved;
    if (!(saved % 32)) yield();
  }
  csv.close();
  pcap.close();
  char msg[44];
  snprintf(msg, sizeof msg, "Saved capture_%04u (%d pkt)", index, saved);
  uiSystemNotice(msg);
}

bool tick() {
  if (viewingSD || !online) return false;
  rx24::pollSniffer(onFrame);
  if (!changed || millis() - lastDraw < 125) return false;
  lastDraw = millis();
  changed = false;
  return true;
}
void stamp(char *buf, size_t n, uint32_t t) {
  snprintf(buf, n, "%02lu:%02lu.%03lu", (unsigned long)(t/60000),
           (unsigned long)(t/1000%60), (unsigned long)(t%1000));
}
void addrText(char *out, size_t n, const uint8_t *a) {
  snprintf(out, n, "%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4]);
}
void row(int i, kit::Row &r) {
  Feed *f = current();
  const int off = visibleOffset(f, i);
  if (off < 0) return;
  const auto &p = f->at(off);
  static char label[40], sub[56], time[20];
  addrText(label, sizeof label, p.addr);
  const char *v = vendorName(p.addr);
  if (v) snprintf(sub, sizeof sub, "%s  /  CH %u  /  %u B", v, unsigned(p.channel), unsigned(p.length));
  else snprintf(sub, sizeof sub, "CH %u  /  %u Mbps  /  %u B", unsigned(p.channel),
                unsigned(p.rate), unsigned(p.length));
  stamp(time, sizeof time, p.time);
  r.label = label;
  r.sub = sub;
  r.subValue = time;
  r.trail = kit::TR_CHEVRON;
}
void draw() {
  Feed *f = current();
  const int vc = visibleCount(f);
  char sub[64];
  if (focused) {
    char a[18]; addrText(a, sizeof a, focusAddr);
    const char *v = vendorName(focusAddr);
    snprintf(sub, sizeof sub, "Filter %s  /  %d shown  /  hold clears", v ? v : a, vc);
  } else if (viewingSD) {
    snprintf(sub, sizeof sub, "SD import  /  %lu packets", (unsigned long)(f ? f->total : 0));
  } else {
    snprintf(sub, sizeof sub, "%d RX  /  %lu pkts  /  hold filter, save", online,
             (unsigned long)(f ? f->total : 0));
  }
  kit::header(inDetail ? "Packet details" : "Packet feed", sub);
  if (!f || (!online && !viewingSD)) {
    kit::message(ICON_RADIO, f ? "No receivers" : "Memory unavailable",
                 f ? "Check Settings / Radios" : "Hold for SD import", kit::ink());
  } else if (inDetail) {
    const auto &d = detail;
    const char *ven = vendorName(d.addr);
    const char *labels[] = {"Address", "Vendor", "Channel", "Data rate", "Length",
                            "PID", "Receiver", "Payload", "Copies"};
    char v[9][28]{};
    addrText(v[0], 28, d.addr);
    snprintf(v[1], 28, "%s", ven ? ven : "Unknown");
    snprintf(v[2], 28, "%u / %u MHz", unsigned(d.channel), 2400u + d.channel);
    snprintf(v[3], 28, "%u Mbps", unsigned(d.rate));
    snprintf(v[4], 28, "%u bytes", unsigned(d.length));
    snprintf(v[5], 28, "%u", unsigned(d.pid));
    snprintf(v[6], 28, "%s%s%s", d.mask&1?"RX1 ":"", d.mask&2?"RX2 ":"", d.mask&4?"RX3":"");
    if (!d.length) snprintf(v[7], 28, "(none)");
    else {
      const int shown = d.length > 11 ? 11 : d.length;
      int pos = 0;
      for (int b = 0; b < shown; ++b) pos += snprintf(v[7] + pos, 28 - pos, "%02X", d.data[b]);
      if (d.length > shown) snprintf(v[7] + pos, 28 - pos, "+");
    }
    snprintf(v[8], 28, "%u", unsigned(d.copies));
    kit::infoTable(105, labels, v, 9, 0);
    kit::footer("packet", "list", true);
    return;
  } else if (vc) {
    if (f->cursor >= vc) f->cursor = vc - 1;   // live inserts can outrun a filter
    if (f->top > f->cursor) f->top = f->cursor;
    kit::list(f->cursor, f->top, vc, row);
    kit::footer("move", "details", true);
    return;
  } else {
    kit::message(ICON_RADIO, focused ? "No matches" : "Listening",
                 focused ? "Hold knob to clear" : "2.4 GHz ESB  /  Hold for SD", kit::ink());
  }
  kit::footer(nullptr, f && !online ? "retry" : "SD log", true);
}
void move(int steps) {
  Feed *f = current();
  if (!f) return;
  const int vc = visibleCount(f);
  if (!vc) return;
  f->cursor = constrain(f->cursor + steps, 0, vc - 1);
  if (inDetail) { const int off = visibleOffset(f, f->cursor); if (off >= 0) detail = f->at(off); }
}
void press() {
  Feed *f = current();
  if (f && !online && !viewingSD) { openLive(); return; }
  if (!f) { toggleLog(); return; }
  if (!visibleCount(f)) { if (!focused) toggleLog(); return; }
  inDetail = !inDetail;
  if (inDetail) { const int off = visibleOffset(f, f->cursor); if (off >= 0) detail = f->at(off); }
}
bool back() {
  if (inDetail) { inDetail = false; return true; }
  if (focused) { focused = false; Feed *f = current(); if (f) f->cursor = f->top = 0; return true; }
  if (viewingSD) { toggleLog(); return true; }
  return false;
}
// knob-hold = filter to the selected device address (hold again clears);
// BOOT-hold = save the shown packets to SD as CSV + PCAP.
void hold(int which) {
  Feed *f = current();
  if (!which) {
    if (focused) { focused = false; if (f) f->cursor = f->top = 0; uiSystemNotice("Filter cleared"); return; }
    if (!f || !f->size) return;
    const int off = visibleOffset(f, f->cursor);
    if (off < 0) return;
    memcpy(focusAddr, f->at(off).addr, 5);
    focused = true; f->cursor = f->top = 0;
    char a[18]; addrText(a, sizeof a, focusAddr);
    const char *v = vendorName(focusAddr);
    char m[40]; snprintf(m, sizeof m, "Filter %s", v ? v : a);
    uiSystemNotice(m);
  } else {
    saveToSd();
  }
}
}
const AppSpec RF_FEED_APP = {packetFeed::enter, packetFeed::leave, packetFeed::draw,
    packetFeed::tick, packetFeed::move, packetFeed::press, packetFeed::back,
    [] { return !packetFeed::viewingSD && packetFeed::online > 0; }, packetFeed::hold};
