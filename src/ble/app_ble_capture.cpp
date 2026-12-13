// Project Skull Breaker v3 — BLE advertising capture (receive-only).
//
// Rides the passive BLE scan engine (src/ble/ble_sniff.cpp): it transmits nothing
// (no SCAN_REQ). The ESP32 controller hands up the REAL advertising address,
// address type, event type, RSSI and advertising-data bytes, but not the raw
// link-layer frame (it validated and stripped the access-address + CRC). To let
// Wireshark dissect it, each saved packet rebuilds a BLE LL advertising PDU
// around that real data: the AdvA and AdvData are real captured bytes; the
// access address (0x8E89BED6), PDU header and a zero CRC are reconstructed, and
// the pcap pseudo-header marks the CRC unchecked. Captures live under
// /bluetooth/captures.

#include <Arduino.h>
#include <SD.h>
#include "apps.h"
#include "storage.h"
#include "ui_kit.h"
#include "ble_sniff.h"
#include <esp_heap_caps.h>

namespace {
namespace cap {
constexpr int capacity = 1024;

struct Feed {
  BleCapFrame e[capacity];
  int head, size, cursor, top;
  uint32_t total;
  BleCapFrame &at(int offset) { return e[(head + capacity - offset) % capacity]; }
  void add(const BleCapFrame &f, bool counts) {
    // Pinned (scrolled off the newest): hold the highlighted row by scrolling the
    // viewport with the cursor; cursor 0 follows live. Only shift for frames that
    // are actually shown, so a filtered-out frame never walks the highlight down.
    if (size && counts && cursor) {
      cursor = min(cursor + 1, capacity - 1);
      top = min(top + 1, capacity - 1);
    }
    head = (head + 1) % capacity;
    e[head] = f;
    size = min(capacity, size + 1);
    ++total;
  }
};

Feed *live;
BleCapFrame detail;
bool running, inDetail, changed;
bool focused;
uint8_t focusAddr[6];
uint32_t began, lastDraw;

Feed *newFeed() {
  return static_cast<Feed *>(heap_caps_calloc(1, sizeof(Feed), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

const char *eventName(uint8_t et) {
  switch (et) {
    case 0: return "ADV_IND"; case 1: return "ADV_DIRECT_IND";
    case 2: return "ADV_SCAN_IND"; case 3: return "ADV_NONCONN_IND";
    case 4: return "SCAN_RSP"; default: return "ADV";
  }
}
uint8_t pduType(uint8_t et) {
  switch (et) {
    case 0: return 0; case 1: return 1; case 2: return 6; case 3: return 2;
    case 4: return 4; default: return 0;
  }
}
// Read a device name (AD type 0x08/0x09) out of the advertising data.
bool deviceName(const BleCapFrame &f, char *out, int n) {
  for (int i = 0; i < f.len;) {
    int length = f.buf[i++];
    if (!length || length > f.len - i) break;
    const uint8_t type = f.buf[i];
    if (type == 0x08 || type == 0x09) {
      int m = length - 1;
      if (m > n - 1) m = n - 1;
      for (int j = 0; j < m; ++j) {
        const uint8_t ch = f.buf[i + 1 + j];
        out[j] = (ch >= 32 && ch <= 126) ? char(ch) : '?';
      }
      out[m] = 0;
      return m > 0;
    }
    i += length;
  }
  out[0] = 0;
  return false;
}

bool matches(const BleCapFrame &f) { return !focused || !memcmp(f.addr, focusAddr, 6); }
int visibleCount(Feed *f) {
  if (!f) return 0;
  if (!focused) return f->size;
  int n = 0;
  for (int i = 0; i < f->size; ++i) if (matches(f->at(i))) ++n;
  return n;
}
int visibleOffset(Feed *f, int displayIndex) {
  if (!focused) return displayIndex;
  int n = 0;
  for (int i = 0; i < f->size; ++i)
    if (matches(f->at(i))) { if (n == displayIndex) return i; ++n; }
  return -1;
}

void startRadio() {
  inDetail = focused = false;
  bleSurveyStart(false);
  running = bleCaptureBegin();
  began = millis();
  lastDraw = millis();
  changed = true;
}
void enter() {
  live = newFeed();
  startRadio();
}
void leave() {
  bleSurveyStop();   // cancel + stop scan first, so the callback can't write
  bleCaptureEnd();
  heap_caps_free(live);
  live = nullptr;
}

// ---- SD save: CSV + reconstructed PCAP (DLT_BLUETOOTH_LE_LL_WITH_PHDR, 256) --
void le32(File &f, uint32_t v) {
  uint8_t b[4] = {uint8_t(v), uint8_t(v >> 8), uint8_t(v >> 16), uint8_t(v >> 24)};
  f.write(b, 4);
}
void le16(File &f, uint16_t v) {
  uint8_t b[2] = {uint8_t(v), uint8_t(v >> 8)};
  f.write(b, 2);
}
void pcapGlobal(File &f) {
  le32(f, 0xa1b2c3d4); le16(f, 2); le16(f, 4);
  le32(f, 0); le32(f, 0); le32(f, 64); le32(f, 256); // LINKTYPE_BLUETOOTH_LE_LL_WITH_PHDR
}
void pcapRecord(File &f, const BleCapFrame &p) {
  const uint32_t t = p.ms - began;
  const uint8_t payloadLen = uint8_t(6 + p.len);          // AdvA + AdvData
  const uint32_t cap = 10u + 4u + 2u + payloadLen + 3u;   // phdr + AA + hdr + payload + CRC
  le32(f, t / 1000); le32(f, (t % 1000) * 1000); le32(f, cap); le32(f, cap);
  // 10-byte BLE pseudo-header (Wireshark LE LL with PHDR).
  uint8_t ph[10] = {0};
  ph[0] = 37;                 // advertising channel (exact one not reported)
  ph[1] = uint8_t(p.rssi);    // signal dBm
  ph[2] = 0;                  // noise
  ph[3] = 0;                  // AA offenses
  ph[4] = 0xD6; ph[5] = 0xBE; ph[6] = 0x89; ph[7] = 0x8E; // reference AA, LE
  const uint16_t flags = 0x0013; // dewhitened | signal valid | ref AA valid; CRC unchecked
  ph[8] = flags & 0xFF; ph[9] = flags >> 8;
  f.write(ph, 10);
  uint8_t aa[4] = {0xD6, 0xBE, 0x89, 0x8E};
  f.write(aa, 4);
  uint8_t hdr[2] = {uint8_t(pduType(p.eventType) | (p.addrType == 1 ? 0x40 : 0)), payloadLen};
  f.write(hdr, 2);
  f.write(const_cast<uint8_t *>(p.addr), 6);
  if (p.len) f.write(const_cast<uint8_t *>(p.buf), p.len);
  uint8_t crc[3] = {0, 0, 0};
  f.write(crc, 3);
}

void saveToSd() {
  Feed *f = live;
  if (!f || !visibleCount(f)) { uiToast("!Nothing to save", ICON_SD_X); return; }
  if (!storageInfo().mounted) { uiToast("!No SD card", ICON_SD_X); return; }
  if (!SD.exists("/bluetooth")) SD.mkdir("/bluetooth");
  if (!SD.exists("/bluetooth/captures") && !SD.mkdir("/bluetooth/captures")) {
    uiToast("!No captures folder", ICON_SD_X); return;
  }
  unsigned index = 1;
  char csvPath[52], pcapPath[52];
  for (; index <= 9999; ++index) {
    snprintf(csvPath, sizeof csvPath, "/bluetooth/captures/capture_%04u.csv", index);
    snprintf(pcapPath, sizeof pcapPath, "/bluetooth/captures/capture_%04u.pcap", index);
    if (!SD.exists(csvPath) && !SD.exists(pcapPath)) break;
    if (!(index % 32)) yield();
  }
  if (index > 9999) { uiToast("!Captures folder full", ICON_SD_X); return; }

  File csv = SD.open(csvPath, FILE_WRITE);
  if (!csv) { uiToast("!Can't write CSV", ICON_SD_X); return; }
  File pcap = SD.open(pcapPath, FILE_WRITE);
  if (!pcap) { csv.close(); SD.remove(csvPath); uiToast("!Can't write PCAP", ICON_SD_X); return; }
  csv.print("time_ms,address,addr_type,event,rssi,adv_len,adv_data\n");
  pcapGlobal(pcap);
  char line[128], hexbuf[66];
  int saved = 0;
  for (int n = f->size - 1; n >= 0; --n) {
    const auto &p = f->at(n);
    if (!matches(p)) continue;
    int pos = 0;
    for (int b = 0; b < p.len && pos < (int)sizeof hexbuf - 2; ++b)
      pos += snprintf(hexbuf + pos, sizeof hexbuf - pos, "%02X", p.buf[b]);
    hexbuf[pos] = 0;
    snprintf(line, sizeof line, "%lu,%02X:%02X:%02X:%02X:%02X:%02X,%s,%s,%d,%u,%s\n",
             (unsigned long)(p.ms - began), p.addr[5], p.addr[4], p.addr[3],
             p.addr[2], p.addr[1], p.addr[0], p.addrType == 1 ? "random" : "public",
             eventName(p.eventType), int(p.rssi), unsigned(p.len), hexbuf);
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
  if (!running) return false;
  bleSurveyPoll(); // drive the passive-scan state machine
  BleCapFrame f;
  int pulled = 0;
  while (pulled < 32 && bleCapturePull(f)) {
    live->add(f, matches(f));
    ++pulled;
    changed = true;
    if (inDetail && !memcmp(f.addr, detail.addr, 6) && f.ms == detail.ms) detail = f;
  }
  if (bleSurveyStatus() == BleSurveyStatus::Starting) changed = true;
  if (!changed || millis() - lastDraw < 150) return false;
  lastDraw = millis();
  changed = false;
  return true;
}

void stamp(char *buf, size_t n, uint32_t t) {
  snprintf(buf, n, "%02lu:%02lu.%03lu", (unsigned long)(t / 60000),
           (unsigned long)(t / 1000 % 60), (unsigned long)(t % 1000));
}
void addrText(char *out, size_t n, const uint8_t *a) { // on-air is LE; show MSB first
  snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", a[5], a[4], a[3], a[2], a[1], a[0]);
}
void row(int i, kit::Row &r) {
  Feed *f = live;
  const int off = visibleOffset(f, i);
  if (off < 0) return;
  const auto &p = f->at(off);
  static char label[40], sub[56], time[20], name[30];
  addrText(label, sizeof label, p.addr);
  if (deviceName(p, name, sizeof name))
    snprintf(sub, sizeof sub, "%s  /  %d dBm", name, int(p.rssi));
  else snprintf(sub, sizeof sub, "%s  /  %d dBm", eventName(p.eventType), int(p.rssi));
  stamp(time, sizeof time, p.ms - began);
  r.label = label;
  r.sub = sub;
  r.subValue = time;
  r.trail = kit::TR_CHEVRON;
}
void draw() {
  Feed *f = live;
  const int vc = visibleCount(f);
  char sub[72];
  if (focused) {
    char a[20]; addrText(a, sizeof a, focusAddr);
    snprintf(sub, sizeof sub, "Filter %s  /  %d shown  /  hold clears", a, vc);
  } else {
    snprintf(sub, sizeof sub, "%lu adv  /  %lu dropped  /  hold filter, save",
             (unsigned long)(f ? f->total : 0), (unsigned long)bleCaptureDropped());
  }
  kit::header(inDetail ? "Advertising details" : "BLE capture", sub);
  const BleSurveyStatus st = bleSurveyStatus();
  if (!f || !running || st == BleSurveyStatus::Failed) {
    kit::message(ICON_BLUETOOTH, st == BleSurveyStatus::Failed ? "BLE failed" : "Memory unavailable",
                 st == BleSurveyStatus::Failed ? "Press to retry" : "Free some memory", kit::ink());
    kit::footer(nullptr, "retry", true);
    return;
  }
  if (inDetail) {
    const auto &d = detail;
    static char nm[30]; deviceName(d, nm, sizeof nm);
    const char *labels[] = {"Address", "Type", "Event", "Name", "Signal", "Adv len", "Adv data"};
    char v[7][28]{};
    addrText(v[0], 28, d.addr);
    snprintf(v[1], 28, "%s", d.addrType == 1 ? "Random" : "Public");
    snprintf(v[2], 28, "%s", eventName(d.eventType));
    snprintf(v[3], 28, "%.27s", nm[0] ? nm : "(none)");
    snprintf(v[4], 28, "%d dBm", int(d.rssi));
    snprintf(v[5], 28, "%u bytes", unsigned(d.len));
    if (!d.len) snprintf(v[6], 28, "(none)");
    else {
      const int shown = d.len > 11 ? 11 : d.len;
      int pos = 0;
      for (int b = 0; b < shown; ++b) pos += snprintf(v[6] + pos, 28 - pos, "%02X", d.buf[b]);
      if (d.len > shown) snprintf(v[6] + pos, 28 - pos, "+");
    }
    kit::infoTable(105, labels, v, 7, 0);
    kit::footer("adv", "list", true);
    return;
  }
  if (vc) {
    if (f->cursor >= vc) f->cursor = vc - 1;
    if (f->top > f->cursor) f->top = f->cursor;
    kit::list(f->cursor, f->top, vc, row);
    kit::footer("move", "details", true);
    return;
  }
  kit::message(ICON_BLUETOOTH, focused ? "No matches" :
               st == BleSurveyStatus::Starting ? "Starting BLE..." : "Listening",
               focused ? "Hold knob to clear" : "Passive scan  /  hold to save", kit::ink());
  kit::footer(nullptr, nullptr, true);
}
void move(int steps) {
  Feed *f = live;
  if (!f) return;
  const int vc = visibleCount(f);
  if (!vc) return;
  f->cursor = constrain(f->cursor + steps, 0, vc - 1);
  if (inDetail) { const int off = visibleOffset(f, f->cursor); if (off >= 0) detail = f->at(off); }
}
void press() {
  Feed *f = live;
  if (f && (!running || bleSurveyStatus() == BleSurveyStatus::Failed)) { startRadio(); return; }
  if (!f || !visibleCount(f)) return;
  inDetail = !inDetail;
  if (inDetail) { const int off = visibleOffset(f, f->cursor); if (off >= 0) detail = f->at(off); }
}
bool back() {
  if (inDetail) { inDetail = false; return true; }
  if (focused) { focused = false; if (live) live->cursor = live->top = 0; return true; }
  return false;
}
void hold(int which) {
  Feed *f = live;
  if (!which) {
    if (focused) { focused = false; if (f) f->cursor = f->top = 0; uiSystemNotice("Filter cleared"); return; }
    if (!f || !f->size) return;
    const int off = visibleOffset(f, f->cursor);
    if (off < 0) return;
    memcpy(focusAddr, f->at(off).addr, 6);
    focused = true; f->cursor = f->top = 0;
    char a[20]; addrText(a, sizeof a, focusAddr);
    char m[40]; snprintf(m, sizeof m, "Filter %s", a);
    uiSystemNotice(m);
  } else {
    saveToSd();
  }
}
} // namespace cap
} // namespace

const AppSpec BLE_CAPTURE_APP = {cap::enter, cap::leave, cap::draw, cap::tick,
    cap::move, cap::press, cap::back,
    [] { return cap::running; }, cap::hold};
