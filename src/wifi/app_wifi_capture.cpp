// Project Skull Breaker v3 — WiFi packet capture (receive-only).
//
// Rides the passive promiscuous engine (src/wifi/wifi_sniff.cpp) so radio
// start/stop and channel hopping use the already-proven path. Every 802.11
// frame the radio overhears (management / data / control, minus its FCS) is
// shown live and can be saved to the SD card as:
//   - a libpcap .pcap (DLT_IEEE802_11, 105) that opens in Wireshark, and
//   - a human-readable .csv summary.
// It transmits nothing. WiFi captures live under /wifi/captures.

#include <Arduino.h>
#include <SD.h>
#include "apps.h"
#include "storage.h"
#include "ui_kit.h"
#include "wifi_sniff.h"
#include "mac_vendor.h"
#include <esp_heap_caps.h>

namespace {

namespace capture {
constexpr int capacity = 1024;

struct Feed {
  CapFrame e[capacity];
  int head, size, cursor, top;
  uint32_t total;
  CapFrame &at(int offset) { return e[(head + capacity - offset) % capacity]; }
  void add(const CapFrame &f, bool counts) {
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
CapFrame detail;
bool running, inDetail, changed;
bool focused;          // filter to a single transmitter (addr2)
uint8_t focusAddr[6];
uint32_t began, lastDraw;

Feed *newFeed() {
  return static_cast<Feed *>(heap_caps_calloc(1, sizeof(Feed), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
}

const char *typeName(uint8_t type, uint8_t sub) {
  if (type == 0) switch (sub) { // management
    case 0: return "Assoc req"; case 1: return "Assoc resp";
    case 2: return "Reassoc req"; case 3: return "Reassoc resp";
    case 4: return "Probe req"; case 5: return "Probe resp";
    case 8: return "Beacon"; case 9: return "ATIM";
    case 10: return "Disassoc"; case 11: return "Auth"; case 12: return "Deauth";
    case 13: return "Action"; default: return "Mgmt";
  }
  if (type == 1) switch (sub) { // control
    case 8: return "Block ACK req"; case 9: return "Block ACK";
    case 11: return "RTS"; case 12: return "CTS"; case 13: return "ACK";
    default: return "Control";
  }
  if (type == 2) return (sub & 8) ? "QoS data" : "Data";
  return "Ext";
}

const char *vendorName(const uint8_t *a) {
  const char *v = macVendor(a);
  return (v && *v && strcmp(v, "Unknown")) ? v : nullptr;
}
bool matches(const CapFrame &f) { return !focused || !memcmp(f.a2, focusAddr, 6); }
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
  sniffStart(false, false);          // promiscuous, hops the driver channel range
  running = sniffRunning() && sniffCaptureBegin();
  if (!running) { sniffStop(); sniffCaptureEnd(); }
  began = millis();
  lastDraw = millis();
  changed = true;
}
void enter() {
  live = newFeed();
  startRadio();
}
void leave() {
  sniffStop();        // promiscuous off first, so the callback stops
  sniffCaptureEnd();  // then free the capture ring
  heap_caps_free(live);
  live = nullptr;
}

// ---- SD save: CSV summary + PCAP (DLT_IEEE802_11, 105) for Wireshark ----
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
  le32(f, 0); le32(f, 0); le32(f, CAP_SNAPLEN); le32(f, 105); // LINKTYPE_IEEE802_11
}
void pcapRecord(File &f, const CapFrame &p) {
  const uint32_t t = p.ms - began;
  le32(f, t / 1000); le32(f, (t % 1000) * 1000); le32(f, p.caplen); le32(f, p.len);
  if (p.caplen) f.write(p.buf, p.caplen);
}

void saveToSd() {
  Feed *f = live;
  if (!f || !visibleCount(f)) { uiToast("!Nothing to save", ICON_SD_X); return; }
  if (!storageInfo().mounted) { uiToast("!No SD card", ICON_SD_X); return; }
  if (!SD.exists("/wifi")) SD.mkdir("/wifi");
  if (!SD.exists("/wifi/captures") && !SD.mkdir("/wifi/captures")) {
    uiToast("!No captures folder", ICON_SD_X); return;
  }
  unsigned index = 1;
  char csvPath[48], pcapPath[48];
  for (; index <= 9999; ++index) {
    snprintf(csvPath, sizeof csvPath, "/wifi/captures/capture_%04u.csv", index);
    snprintf(pcapPath, sizeof pcapPath, "/wifi/captures/capture_%04u.pcap", index);
    if (!SD.exists(csvPath) && !SD.exists(pcapPath)) break;
    if (!(index % 32)) yield();
  }
  if (index > 9999) { uiToast("!Captures folder full", ICON_SD_X); return; }

  File csv = SD.open(csvPath, FILE_WRITE);
  if (!csv) { uiToast("!Can't write CSV", ICON_SD_X); return; }
  File pcap = SD.open(pcapPath, FILE_WRITE);
  if (!pcap) { csv.close(); SD.remove(csvPath); uiToast("!Can't write PCAP", ICON_SD_X); return; }
  csv.print("time_ms,channel,rssi,type,src,dst,len\n");
  pcapGlobal(pcap);
  char line[96];
  int saved = 0;
  for (int n = f->size - 1; n >= 0; --n) { // oldest first = ascending time
    const auto &p = f->at(n);
    if (!matches(p)) continue;
    snprintf(line, sizeof line,
             "%lu,%u,%d,%s,%02X%02X%02X%02X%02X%02X,%02X%02X%02X%02X%02X%02X,%u\n",
             (unsigned long)(p.ms - began), unsigned(p.channel), int(p.rssi),
             typeName(p.type, p.subtype),
             p.a2[0], p.a2[1], p.a2[2], p.a2[3], p.a2[4], p.a2[5],
             p.a1[0], p.a1[1], p.a1[2], p.a1[3], p.a1[4], p.a1[5], unsigned(p.len));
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
  CapFrame f;
  int pulled = 0;
  while (pulled < 32 && sniffCapturePull(f)) {
    live->add(f, matches(f));
    ++pulled;
    changed = true;
    if (inDetail && !memcmp(f.a2, detail.a2, 6) && f.type == detail.type &&
        f.subtype == detail.subtype && f.ms == detail.ms) detail = f;
  }
  if (!changed || millis() - lastDraw < 150) return false;
  lastDraw = millis();
  changed = false;
  return true;
}

void stamp(char *buf, size_t n, uint32_t t) {
  snprintf(buf, n, "%02lu:%02lu.%03lu", (unsigned long)(t / 60000),
           (unsigned long)(t / 1000 % 60), (unsigned long)(t % 1000));
}
void macText(char *out, size_t n, const uint8_t *a) {
  snprintf(out, n, "%02X:%02X:%02X:%02X:%02X:%02X", a[0], a[1], a[2], a[3], a[4], a[5]);
}
void row(int i, kit::Row &r) {
  Feed *f = live;
  const int off = visibleOffset(f, i);
  if (off < 0) return;
  const auto &p = f->at(off);
  static char label[40], sub[56], time[20];
  macText(label, sizeof label, p.a2);
  const char *v = vendorName(p.a2);
  if (v) snprintf(sub, sizeof sub, "%s  /  %s  /  CH%u", typeName(p.type, p.subtype), v, unsigned(p.channel));
  else snprintf(sub, sizeof sub, "%s  /  CH%u  /  %d dBm", typeName(p.type, p.subtype),
                unsigned(p.channel), int(p.rssi));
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
    char a[20]; macText(a, sizeof a, focusAddr);
    const char *v = vendorName(focusAddr);
    snprintf(sub, sizeof sub, "Filter %s  /  %d shown  /  hold clears", v ? v : a, vc);
  } else {
    snprintf(sub, sizeof sub, "%lu frames  /  %lu dropped  /  hold filter, save",
             (unsigned long)(f ? f->total : 0), (unsigned long)sniffCaptureDropped());
  }
  kit::header(inDetail ? "Frame details" : "Packet capture", sub);
  if (!f || !running) {
    kit::message(ICON_WIFI, f ? "WiFi radio off" : "Memory unavailable",
                 f ? "Press to retry" : "Free some memory", kit::ink());
    kit::footer(nullptr, f ? "retry" : nullptr, true);
    return;
  }
  if (inDetail) {
    const auto &d = detail;
    const char *ven = vendorName(d.a2);
    const char *labels[] = {"Type", "Transmitter", "Vendor", "Receiver",
                            "Channel", "Signal", "Length", "Payload"};
    char v[8][28]{};
    snprintf(v[0], 28, "%s", typeName(d.type, d.subtype));
    macText(v[1], 28, d.a2);
    snprintf(v[2], 28, "%s", ven ? ven : "Unknown");
    macText(v[3], 28, d.a1);
    snprintf(v[4], 28, "%u / %u MHz", unsigned(d.channel), 2407u + d.channel * 5u);
    snprintf(v[5], 28, "%d dBm", int(d.rssi));
    snprintf(v[6], 28, "%u bytes", unsigned(d.len));
    if (!d.caplen) snprintf(v[7], 28, "(none)");
    else {
      const int shown = d.caplen > 11 ? 11 : d.caplen;
      int pos = 0;
      for (int b = 0; b < shown; ++b) pos += snprintf(v[7] + pos, 28 - pos, "%02X", d.buf[b]);
      if (d.caplen > shown) snprintf(v[7] + pos, 28 - pos, "+");
    }
    kit::infoTable(105, labels, v, 8, 0);
    kit::footer("frame", "list", true);
    return;
  }
  if (vc) {
    if (f->cursor >= vc) f->cursor = vc - 1;
    if (f->top > f->cursor) f->top = f->cursor;
    kit::list(f->cursor, f->top, vc, row);
    kit::footer("move", "details", true);
    return;
  }
  kit::message(ICON_WIFI, focused ? "No matches" : "Listening",
               focused ? "Hold knob to clear" : "802.11  /  hold to save", kit::ink());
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
  if (f && !running) { startRadio(); return; }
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
    memcpy(focusAddr, f->at(off).a2, 6);
    focused = true; f->cursor = f->top = 0;
    char a[20]; macText(a, sizeof a, focusAddr);
    const char *v = vendorName(focusAddr);
    char m[40]; snprintf(m, sizeof m, "Filter %s", v ? v : a);
    uiSystemNotice(m);
  } else {
    saveToSd();
  }
}
} // namespace capture
} // namespace

const AppSpec WIFI_CAPTURE_APP = {capture::enter, capture::leave, capture::draw,
    capture::tick, capture::move, capture::press, capture::back,
    [] { return capture::running; }, capture::hold};
