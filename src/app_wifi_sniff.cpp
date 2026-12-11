// Project Skull Breaker v3 — passive WiFi sniffer screens. All views over
// one promiscuous engine (src/wifi_sniff.cpp). Receive-only; no transmit.
//
// One AppSpec per sniffer sets a `view` in enter(); the shared draw/tick/
// move/select switch on it. Graphs follow the Project SKULLBREAKER v2 look:
// bordered rounded cards, line rate-graphs, bar charts, thermal waterfall.

#include <Arduino.h>
#include <math.h>
#include <string.h>
#include "apps.h"
#include "render.h"
#include "settings.h"
#include "ui_kit.h"
#include "wifi_sniff.h"
#include "wifi_ssid_groups.h"

namespace {
using rd::hex;
using rd::W;

enum View : uint8_t { V_PROBES, V_HIDDEN, V_BEACONS, V_STATIONS, V_DEAUTH,
                      V_PACKETS, V_EAPOL, V_PWN, V_SECURITY, V_VENDOR };
View view = V_PROBES;
int sel = 0, top = 0;
uint32_t lastDraw = 0;
SsidGroup beaconGroups[SNIFF_MAX_APS];
struct BeaconRow {
  char ssid[33];
  int8_t rssi;
  uint8_t auth;
};
BeaconRow beaconRows[SNIFF_MAX_APS];
int beaconGroupCount = 0;

const char *ssidOr(const char *s) { return s && s[0] ? s : "(hidden)"; }

void startView(View v) {
  view = v;
  sel = top = 0;
  beaconGroupCount = 0;
  sniffStart(v == V_PACKETS);
}
void stopView() { sniffStop(); }

bool tick() {
  sniffPoll();
  const uint32_t now = millis();
  if (now - lastDraw < (view == V_PACKETS ? 65U : 350U)) return false;
  lastDraw = now;
  return true;
}

// Header subtitle shared by the live views.
const char *liveSub() {
  static char b[40];
  const SniffTotals &t = sniffTotals();
  const int rate = t.pktRate[t.sampleHead] * 4; // samples are ~250 ms
  snprintf(b, sizeof b, "Ch %d (hopping)  -  %d pkt/s", sniffChannel(), rate);
  return b;
}

// ---- v2-style line rate graph in a bordered card ----
void rateCard(int x, int y, int w, int h, const uint16_t *s, uint8_t head, int floor, uint16_t col,
              const char *caption) {
  const kit::Pal &p = kit::pal();
  rd::fillRoundRect(x, y, w, h, 6, p.surf);
  rd::strokeRoundRect(x, y, w, h, 6, 1, p.border);
  int mx = floor;
  for (int i = 0; i < SNIFF_RATE; i++) if (s[i] > mx) mx = s[i];
  const int gy = y + h - 12, gh = h - 37;
  rd::fillRect(x + 6, gy, w - 12, 1, p.line);
  float px = x + 6, py = gy;
  for (int i = 0; i < SNIFF_RATE; i++) {
    const uint16_t v = s[(head + 1 + i) % SNIFF_RATE]; // oldest..newest
    const float cx = x + 6 + (w - 12) * i / (float)(SNIFF_RATE - 1);
    const float cy = gy - (float)v * gh / mx;
    if (i) rd::line(px, py, cx, cy, col, 255, 2);
    px = cx;
    py = cy;
  }
  rd::text(kit::fSmall(), x + 8, y + 5, caption, p.text2);
  char m[12];
  snprintf(m, sizeof m, "%d", mx);
  rd::textRight(kit::fSmall(), x + w - 8, y + 5, m, p.text3);
}

// ---- list row builders ----
void probeRow(int i, kit::Row &r) {
  const SniffProbe &pr = sniffProbeAt(i);
  r.label = pr.ssid[0] ? pr.ssid : "(broadcast)";
  r.bars = -1;
  static char s[40];
  char mac[18];
  sniffFormatMac(pr.mac, mac);
  const char *vend = sniffVendor(pr.mac);
  snprintf(s, sizeof s, "%s   x%u   %d dBm", vend[0] ? vend : mac, pr.count, pr.rssi);
  r.sub = s;
}

void beaconRow(int i, kit::Row &r) {
  const SsidGroup &group = beaconGroups[i];
  const BeaconRow &a = beaconRows[i];
  char channels[24];
  formatWifiChannels(group.channels, channels);
  r.label = ssidOr(a.ssid);
  r.bars = a.rssi >= -55 ? 4 : a.rssi >= -67 ? 3 : a.rssi >= -78 ? 2 : a.rssi >= -88 ? 1 : 0;
  static char s[64];
  snprintf(s, sizeof s, "Ch %s   %d dBm   %s", channels, a.rssi, sniffAuthName(a.auth));
  r.sub = s;
}

void hiddenRow(int i, kit::Row &r) {
  const SniffAp &a = sniffApAt(i);
  static char lb[40], s[44], mac[18];
  sniffFormatMac(a.bssid, mac);
  if (a.ssid[0]) { snprintf(lb, sizeof lb, "%s", a.ssid); r.label = lb; r.trail = kit::TR_CHECK; }
  else { r.label = "(hidden)"; }
  snprintf(s, sizeof s, "%s  -  Ch %u", mac, a.channel);
  r.sub = s;
}

void staRow(int i, kit::Row &r) {
  const SniffSta &st = sniffStaAt(i);
  static char lb[20], s[44], mac[18];
  sniffFormatMac(st.mac, mac);
  const char *vend = sniffVendor(st.mac);
  snprintf(lb, sizeof lb, "%s", vend[0] ? vend : "Station");
  r.label = lb;
  snprintf(s, sizeof s, "%s  -  x%u  -  %d dBm", mac, st.pkts, st.rssi);
  r.sub = s;
}

void eapolRow(int i, kit::Row &r) {
  const SniffEapol &e = sniffEapolAt(i);
  static char lb[24], bss[18];
  sniffFormatMac(e.bssid, bss);
  snprintf(lb, sizeof lb, e.pmkid ? "PMKID (M%u)" : "Handshake M%u", e.msg);
  r.label = lb;
  r.trail = e.pmkid ? kit::TR_CHECK : kit::TR_NONE;
  r.sub = bss;
}

void pwnName(const char *ssid, char *out, int n) {
  const char *k = strstr(ssid, "\"name\":\"");
  if (!k) { snprintf(out, n, "pwnagotchi"); return; }
  k += 8;
  int i = 0;
  while (k[i] && k[i] != '"' && i < n - 1) { out[i] = k[i]; i++; }
  out[i] = 0;
  if (!out[0]) snprintf(out, n, "pwnagotchi");
}

// Build the list of AP indices matching the current view's filter.
int filtered[SNIFF_MAX_APS];
int buildFiltered(bool (*keep)(const SniffAp &)) {
  int n = 0;
  for (int i = 0; i < sniffApCount(); i++) if (keep(sniffApAt(i))) filtered[n++] = i;
  return n;
}
bool keepHidden(const SniffAp &a) { return a.hidden || a.ssid[0] == 0; }
bool keepPwn(const SniffAp &a) { return sniffIsPwnagotchi(a.ssid); }

int hidView = 0, pwnView = 0;
void hiddenRowF(int i, kit::Row &r) { hiddenRow(filtered[i], r); }
void pwnRowF(int i, kit::Row &r) {
  const SniffAp &a = sniffApAt(filtered[i]);
  static char nm[24], s[40];
  pwnName(a.ssid, nm, sizeof nm);
  r.label = nm;
  r.icon = ICON_BLUETOOTH;
  snprintf(s, sizeof s, "Ch %u  -  %d dBm", a.channel, a.rssi);
  r.sub = s;
}

// ---- dashboards ----
void drawEmpty(const AlphaMask *icon, const char *what) {
  char b[40];
  snprintf(b, sizeof b, "Listening on channel %d...", sniffChannel());
  kit::message(icon, "Listening", b, kit::ink());
}

void drawList(const char *title, int count, void (*rowAt)(int, kit::Row &), const AlphaMask *emptyIcon) {
  kit::header(title, liveSub());
  if (count <= 0) { drawEmpty(emptyIcon, title); kit::footer(nullptr, nullptr, true); return; }
  if (sel >= count) sel = count - 1;
  kit::list(sel, top, count, rowAt);
  kit::footer("move", nullptr, true);
}

void drawDeauth() {
  const kit::Pal &p = kit::pal();
  const SniffTotals &t = sniffTotals();
  kit::header("Deauth detector", liveSub());
  const int y0 = kit::contentTop();
  // big count
  char big[12];
  snprintf(big, sizeof big, "%lu", (unsigned long)t.deauths);
  const AAFont &fb = kit::fBig();
  const uint16_t red = hex(0xFF304F);
  rd::text(fb, 20, y0 + 2, big, t.deauths ? red : p.text3);
  rd::text(kit::fSmall(), 20 + rd::textWidth(fb, big) + 10, y0 + 2 + fb.ascent - kit::fSmall().ascent,
           "deauth / disassoc frames", p.text2);
  // rate graph
  rateCard(14, y0 + 62, W - 28, 92, t.deauthRate, t.sampleHead, 4, red,
           "Deauth frames over time");
  // recent events
  const int ly = y0 + 166;
  rd::text(kit::fBody(), 16, ly, "Recent events", p.text2);
  int n = sniffDeauthCount();
  if (n > 4) n = 4;
  for (int i = 0; i < n; i++) {
    const SniffDeauth &d = sniffDeauthAt(i);
    char src[18], dst[18], line[64];
    sniffFormatMac(d.src, src);
    sniffFormatMac(d.dst, dst);
    snprintf(line, sizeof line, "%s > %s  ch%u r%u", src, dst, d.channel, d.reason);
    char b[64];
    rd::text(kit::fSmall(), 16, ly + 22 + i * 20, kit::fit(kit::fSmall(), line, W - 32, b, sizeof b), p.text);
  }
  if (!sniffDeauthCount())
    rd::text(kit::fSmall(), 16, ly + 24, "None seen - looks clean", p.text3);
  kit::footer(nullptr, nullptr, true);
}

// Palette stops and bilinear history sampling from V2's WiFi waterfall
// (MainMenu.cpp, d537fe3), adapted to this framebuffer.
uint16_t waterfallColor(int level) {
  struct Stop { int level, r, g, b; };
  static constexpr Stop stops[] = {
      {7, 0, 0, 0}, {24, 0, 3, 16}, {48, 0, 12, 52}, {76, 0, 42, 135},
      {104, 0, 125, 225}, {132, 0, 225, 235}, {160, 42, 215, 130},
      {190, 188, 220, 48}, {218, 255, 174, 30}, {242, 255, 62, 82},
      {255, 255, 255, 255}};
  if (level < stops[0].level) return 0;
  for (unsigned i = 1; i < sizeof stops / sizeof stops[0]; ++i) {
    const Stop &lo = stops[i - 1], &hi = stops[i];
    if (level > hi.level) continue;
    auto mix = [&](int a, int b) { return a + (b - a) * (level - lo.level) / (hi.level - lo.level); };
    return hex((mix(lo.r, hi.r) << 16) | (mix(lo.g, hi.g) << 8) | mix(lo.b, hi.b));
  }
  return hex(0xFFFFFF);
}

void drawWaterfall(int y) {
  const kit::Pal &p = kit::pal();
  const SniffWaterfall &history = sniffWaterfall();
  constexpr int x = 12, w = W - x * 2, h = 204;
  constexpr int plotX = x + 11, plotW = w - 22, plotH = 150;
  const int plotY = y + 33;
  rd::fillRoundRect(x, y, w, h, 8, p.surf);
  rd::strokeRoundRect(x, y, w, h, 8, 1, p.border);
  rd::text(kit::fBody(), plotX, y + 7, "Channel waterfall", p.text);
  rd::textRight(FONT_MONO, x + w - 11, y + 10, "NEWEST FIRST", p.text2);
  rd::fillRect(plotX, plotY, plotW, plotH, 0);
  if (!history.count) {
    rd::textCentered(FONT_MONO, W / 2, plotY + 60,
                     history.rows ? "Waiting for Wi-Fi activity" : "Waterfall unavailable",
                     hex(0xA9B5C9));
  } else {
    static uint16_t palette[256];
    static bool prepared = false;
    if (!prepared) {
      for (int i = 0; i < 256; ++i) palette[i] = waterfallColor(i);
      prepared = true;
    }
    for (int row = 0; row < plotH; ++row) {
      const int age = row * (WATERFALL_ROWS - 1) * 256 / (plotH - 1);
      const int age0 = age >> 8, fraction = age & 255;
      if (age0 >= history.count) break;
      const int age1 = min(age0 + 1, history.count - 1);
      const auto &a = history.rows[(history.head + WATERFALL_ROWS - 1 - age0) % WATERFALL_ROWS];
      const auto &b = history.rows[(history.head + WATERFALL_ROWS - 1 - age1) % WATERFALL_ROWS];
      uint16_t *dst = rd::buffer() + (plotY + row) * W + plotX;
      for (int col = 0; col < plotW; ++col) {
        const int pos = col * (WATERFALL_WIDTH - 1) * 256 / (plotW - 1);
        const int left = pos >> 8, right = min(left + 1, WATERFALL_WIDTH - 1), offset = pos & 255;
        const int top = (a[left] * (256 - offset) + a[right] * offset) >> 8;
        const int bottom = (b[left] * (256 - offset) + b[right] * offset) >> 8;
        dst[col] = palette[(top * (256 - fraction) + bottom * fraction) >> 8];
      }
    }
  }
  const int axisY = plotY + plotH;
  for (int channel : {1, 6, 11, 13}) {
    const int cx = plotX + (channel - 1) * (plotW - 1) / (SNIFF_CHANNELS - 1);
    char label[4];
    snprintf(label, sizeof label, "%d", channel);
    const int half = rd::textWidth(FONT_MONO, label) / 2;
    rd::textCentered(FONT_MONO, constrain(cx, plotX + half, plotX + plotW - half),
                     axisY, label, channel == sniffChannel() ? kit::ink() : p.text2);
  }
}

void drawPackets() {
  const kit::Pal &p = kit::pal();
  const SniffTotals &t = sniffTotals();
  kit::header("Packet monitor", liveSub());
  const int y0 = kit::contentTop();
  rateCard(12, y0, W - 24, 73, t.pktRate, t.sampleHead, 8, kit::accent(),
           "Packets per 250 ms");
  drawWaterfall(y0 + 81);
  // type breakdown bar
  const uint32_t tot = t.packets ? t.packets : 1;
  const int by = y0 + 294, bx = 16, bw = W - 32;
  struct Seg { const char *n; uint32_t v; uint16_t c; } segs[] = {
      {"MGMT", t.mgmt, kit::accent()}, {"DATA", t.data, hex(0x00D9FF)}, {"CTRL", t.ctrl, hex(0x8858FF)}};
  int sx = bx;
  rd::fillRoundRect(bx, by, bw, 14, 4, p.surfSel);
  for (auto &s : segs) {
    int sw = (int)((uint64_t)bw * s.v / tot);
    if (sw > 0) rd::fillRect(sx, by, sx + sw > bx + bw ? bx + bw - sx : sw, 14, s.c);
    sx += sw;
  }
  int lx = bx;
  for (auto &s : segs) {
    char b[24];
    snprintf(b, sizeof b, "%s %u%%", s.n, (unsigned)((uint64_t)s.v * 100 / tot));
    rd::fillRect(lx, by + 24, 10, 10, s.c);
    lx = rd::text(kit::fSmall(), lx + 14, by + 24, b, p.text2) + 14;
  }
  kit::footer(nullptr, nullptr, true);
}

void drawSecurity() {
  const kit::Pal &p = kit::pal();
  kit::header("Security overview", "Advertised security by access point");
  const int total = sniffApCount();
  if (!total) {
    drawEmpty(ICON_POWER, "Security overview");
    kit::footer(nullptr, nullptr, true);
    return;
  }

  int count[AUTH_COUNT]{};
  for (int i = 0; i < total; ++i) {
    const uint8_t auth = sniffApAt(i).auth;
    ++count[auth < AUTH_COUNT ? static_cast<SniffAuth>(auth) : AUTH_UNKNOWN];
  }

  constexpr int x = 12, w = W - 24;
  const int y0 = kit::contentTop();
  rd::fillRoundRect(x, y0, w, 50, 8, p.surf);
  rd::strokeRoundRect(x, y0, w, 50, 8, 1, p.border);
  const int stats[] = {total, count[AUTH_OPEN], count[AUTH_UNKNOWN]};
  const char *const labels[] = {"Seen APs", "Open", "Unknown"};
  for (int i = 0; i < 3; ++i) {
    const int cx = x + (2 * i + 1) * w / 6;
    char n[8];
    snprintf(n, sizeof n, "%d", stats[i]);
    rd::textCentered(FONT_MONO, cx, y0 + 6, n, i == 1 && stats[i] ? hex(0xE76A45) : p.text);
    rd::textCentered(kit::fSmall(), cx, y0 + 25, labels[i], p.text2);
    if (i) rd::fillRect(x + i * w / 3, y0 + 9, 1, 32, p.line);
  }

  constexpr int rowH = 29, chartX = 112, chartW = 133;
  const int yStart = y0 + 59;
  rd::fillRoundRect(x, yStart, w, AUTH_COUNT * rowH + 5, 8, p.surf);
  rd::strokeRoundRect(x, yStart, w, AUTH_COUNT * rowH + 5, 8, 1, p.border);
  for (int i = 0; i < AUTH_COUNT; ++i) {
    const int y = yStart + i * rowH;
    const uint16_t ink = count[i] ? p.text : p.text3;
    rd::text(kit::fSmall(), x + 12, y + 8, sniffAuthName(i), ink);
    rd::fillRoundRect(chartX, y + 13, chartW, 4, 2, p.surfSel);
    if (count[i]) {
      const uint16_t color = i == AUTH_OPEN ? hex(0xE76A45) :
                             i == AUTH_UNKNOWN ? p.text3 : kit::ink();
      rd::fillRoundRect(chartX, y + 13, max(4, chartW * count[i] / total), 4, 2, color);
    }
    char n[8];
    snprintf(n, sizeof n, "%d", count[i]);
    rd::textRight(FONT_MONO, W - x - 14, y + 7, n, ink);
    if (i + 1 < AUTH_COUNT) rd::fillRect(x + 12, y + rowH, w - 24, 1, p.line);
  }
  kit::footer(nullptr, nullptr, true);
}

struct VendAgg { char name[12]; int count; };
VendAgg vends[20];
int vendN = 0;
void addVend(const char *v) {
  const char *name = v[0] ? v : "Unknown";
  for (int i = 0; i < vendN; i++) if (strcmp(vends[i].name, name) == 0) { vends[i].count++; return; }
  if (vendN < 20) { snprintf(vends[vendN].name, sizeof vends[0].name, "%s", name); vends[vendN].count = 1; vendN++; }
}
void drawVendor() {
  const kit::Pal &p = kit::pal();
  kit::header("Vendor summary", liveSub());
  vendN = 0;
  for (int i = 0; i < sniffApCount(); i++) addVend(sniffVendor(sniffApAt(i).bssid));
  for (int i = 0; i < sniffStaCount(); i++) addVend(sniffVendor(sniffStaAt(i).mac));
  // sort by count (simple insertion)
  for (int i = 1; i < vendN; i++) {
    VendAgg v = vends[i];
    int j = i - 1;
    while (j >= 0 && vends[j].count < v.count) { vends[j + 1] = vends[j]; j--; }
    vends[j + 1] = v;
  }
  const int y0 = kit::contentTop();
  if (!vendN) { drawEmpty(ICON_FOLDER, "Vendor summary"); kit::footer(nullptr, nullptr, true); return; }
  int mx = 1;
  for (int i = 0; i < vendN; i++) if (vends[i].count > mx) mx = vends[i].count;
  const int rh = 26, bx = 96, bw = W - bx - 48, show = min(vendN, (kit::contentBottom() - y0) / rh);
  for (int i = 0; i < show; i++) {
    const int y = y0 + 4 + i * rh;
    rd::text(kit::fBody(), 16, y + 3, vends[i].name, p.text);
    rd::fillRoundRect(bx, y + 2, bw, 13, 4, p.surfSel);
    rd::fillRoundRect(bx, y + 2, max(6, bw * vends[i].count / mx), 13, 4, kit::accent());
    char n[6];
    snprintf(n, sizeof n, "%d", vends[i].count);
    rd::textRight(kit::fBody(), W - 16, y + 3, n, p.text);
  }
  kit::footer(nullptr, nullptr, true);
}

// ---- dispatch ----
void draw() {
  switch (view) {
    case V_PROBES: drawList("Probe requests", sniffProbeCount(), probeRow, ICON_WIFI); break;
    case V_HIDDEN: hidView = buildFiltered(keepHidden); drawList("Hidden SSIDs", hidView, hiddenRowF, ICON_THEME); break;
    case V_BEACONS:
      beaconGroupCount = groupWifiSsids(sniffApAt, sniffApCount(), beaconGroups);
      // Repainting a selection must use the same data as the other visible
      // rows, even if the live table changes before the next full draw.
      for (int i = 0; i < beaconGroupCount; ++i) {
        const SniffAp &ap = sniffApAt(beaconGroups[i].rep);
        memcpy(beaconRows[i].ssid, ap.ssid, sizeof ap.ssid);
        beaconRows[i].rssi = ap.rssi;
        beaconRows[i].auth = ap.auth;
      }
      sel = constrain(sel, 0, max(0, beaconGroupCount - 1));
      drawList("Beacons", beaconGroupCount, beaconRow, ICON_RADIO);
      break;
    case V_STATIONS: drawList("Stations", sniffStaCount(), staRow, ICON_SYSTEM); break;
    case V_DEAUTH: drawDeauth(); break;
    case V_PACKETS: drawPackets(); break;
    case V_EAPOL: drawList("EAPOL / PMKID", sniffEapolCount(), eapolRow, ICON_SD); break;
    case V_PWN: pwnView = buildFiltered(keepPwn); drawList("Pwnagotchi", pwnView, pwnRowF, ICON_BLUETOOTH); break;
    case V_SECURITY: drawSecurity(); break;
    case V_VENDOR: drawVendor(); break;
  }
}

int listCount() {
  switch (view) {
    case V_PROBES: return sniffProbeCount();
    case V_HIDDEN: return hidView;
    case V_BEACONS: return beaconGroupCount;
    case V_STATIONS: return sniffStaCount();
    case V_EAPOL: return sniffEapolCount();
    case V_PWN: return pwnView;
    default: return 0;
  }
}
void move(int s) {
  const int n = listCount();
  if (view == V_BEACONS) {
    kit::moveList(s, sel, top, n, beaconRow);
    return;
  }
  if (n > 0) sel = constrain(sel + s, 0, n - 1);
}
bool awake() { return true; }

} // namespace

#define SNIFF_APP(NAME, V) \
  const AppSpec NAME = {[] { startView(V); }, stopView, draw, tick, move, nullptr, nullptr, awake};

SNIFF_APP(WIFI_PROBES_APP, V_PROBES)
SNIFF_APP(WIFI_HIDDEN_APP, V_HIDDEN)
SNIFF_APP(WIFI_BEACONS_APP, V_BEACONS)
SNIFF_APP(WIFI_STATIONS_APP, V_STATIONS)
SNIFF_APP(WIFI_DEAUTH_APP, V_DEAUTH)
SNIFF_APP(WIFI_PACKETS_APP, V_PACKETS)
SNIFF_APP(WIFI_EAPOL_APP, V_EAPOL)
SNIFF_APP(WIFI_PWN_APP, V_PWN)
SNIFF_APP(WIFI_SECURITY_APP, V_SECURITY)
SNIFF_APP(WIFI_VENDOR_APP, V_VENDOR)
