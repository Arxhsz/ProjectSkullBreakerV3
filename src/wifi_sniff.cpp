// Project Skull Breaker v3 — passive 802.11 sniffer engine. See wifi_sniff.h.
// Receives only (promiscuous mode); never transmits.

#include "wifi_sniff.h"
#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>

namespace {

// ---- lock-free SPSC ring: callback writes, sniffPoll() reads ----
struct RawPkt {
  uint8_t type, subtype, channel;
  int8_t rssi;
  uint8_t a1[6], a2[6], a3[6];
  uint8_t ssidLen;
  char ssid[33];
  uint8_t reason;     // deauth/disassoc reason
  uint8_t auth;       // beacon/probe-resp security (see sniffAuthName)
  uint8_t eapolMsg;   // 0 = not EAPOL, else 1..4
  bool pmkid;
};
constexpr int RING = 256;
RawPkt ring[RING];
volatile uint16_t ringHead = 0, ringTail = 0;
volatile uint32_t dropped = 0;

bool running = false;
int lockChannel = 0;       // 0 = hop
int curChannel = 1;
uint32_t lastHop = 0, lastSample = 0;
uint32_t secPackets = 0, secDeauth = 0;

SniffTotals totals;
SniffAp aps[SNIFF_MAX_APS];
int apN = 0;
SniffSta stas[SNIFF_MAX_STAS];
int staN = 0;
SniffProbe probes[SNIFF_MAX_PROBES];
int probeN = 0;
SniffDeauth deauths[SNIFF_MAX_DEAUTH];
int deauthN = 0;
SniffEapol eapols[SNIFF_MAX_EAPOL];
int eapolN = 0;

bool macEq(const uint8_t *a, const uint8_t *b) { return memcmp(a, b, 6) == 0; }
bool macZero(const uint8_t *a) {
  for (int i = 0; i < 6; i++) if (a[i]) return false;
  return true;
}

// Security from a beacon/probe-response: capability privacy bit + RSN/WPA IEs.
// Tagged params start at offset 36 (after the 12-byte fixed body); capability
// info is the 2 bytes at offset 34.
uint8_t authFromBeacon(const uint8_t *p, int len) {
  if (len < 36) return 0;
  const bool privacy = p[34] & 0x10;
  bool rsn = false, wpa = false, sae = false;
  int o = 36;
  while (o + 2 <= len) {
    const uint8_t id = p[o], l = p[o + 1];
    if (o + 2 + l > len) break;
    if (id == 48) { // RSN IE
      rsn = true;
      for (int k = o + 2; k + 3 < o + 2 + l && k + 3 < len; k++)
        if (p[k] == 0x00 && p[k + 1] == 0x0F && p[k + 2] == 0xAC && p[k + 3] == 8) sae = true;
    } else if (id == 221 && l >= 4 && p[o + 2] == 0x00 && p[o + 3] == 0x50 && p[o + 4] == 0xF2 && p[o + 5] == 1) {
      wpa = true; // Microsoft WPA IE
    }
    o += 2 + l;
  }
  if (rsn && sae) return 5; // WPA3
  if (rsn) return 3;        // WPA2 (mixed WPA/WPA2 shown as WPA2)
  if (wpa) return 2;        // WPA
  if (privacy) return 1;    // WEP
  return 0;                 // open
}

// ---- promiscuous callback (WiFi task): parse compact record, push ----
void onRx(void *buf, wifi_promiscuous_pkt_type_t ptype) {
  const wifi_promiscuous_pkt_t *pkt = (const wifi_promiscuous_pkt_t *)buf;
  const uint8_t *p = pkt->payload;
  const int len = pkt->rx_ctrl.sig_len;
  if (len < 24) return;
  const uint16_t next = (ringHead + 1) % RING;
  if (next == ringTail) { dropped++; return; }
  RawPkt &r = ring[ringHead];
  const uint16_t fc = p[0] | (p[1] << 8);
  r.type = (fc >> 2) & 3;
  r.subtype = (fc >> 4) & 0xF;
  r.channel = pkt->rx_ctrl.channel;
  r.rssi = pkt->rx_ctrl.rssi;
  memcpy(r.a1, p + 4, 6);
  memcpy(r.a2, p + 10, 6);
  memcpy(r.a3, p + 16, 6);
  r.ssidLen = 0;
  r.ssid[0] = 0;
  r.reason = 0;
  r.auth = 0;
  r.eapolMsg = 0;
  r.pmkid = false;

  if (r.type == 0) { // management
    if (r.subtype == 8 || r.subtype == 5) { // beacon / probe response: SSID at 36
      if (len > 38 && p[36] == 0) {
        uint8_t sl = p[37];
        if (sl > 32) sl = 32;
        if (38 + sl <= len) { memcpy(r.ssid, p + 38, sl); r.ssid[sl] = 0; r.ssidLen = sl; }
      }
      r.auth = authFromBeacon(p, len);
    } else if (r.subtype == 4) { // probe request: SSID at 24
      if (len > 26 && p[24] == 0) {
        uint8_t sl = p[25];
        if (sl > 32) sl = 32;
        if (26 + sl <= len) { memcpy(r.ssid, p + 26, sl); r.ssid[sl] = 0; r.ssidLen = sl; }
      }
    } else if (r.subtype == 12 || r.subtype == 10) { // deauth / disassoc
      if (len >= 26) r.reason = p[24];
    }
  } else if (r.type == 2) { // data: look for EAPOL
    int hdr = 24;
    if (r.subtype & 0x08) hdr += 2; // QoS data
    if (len >= hdr + 10 && p[hdr] == 0xAA && p[hdr + 1] == 0xAA && p[hdr + 6] == 0x88 && p[hdr + 7] == 0x8E) {
      const int e = hdr + 8;
      if (len >= e + 7 && p[e + 1] == 3) { // EAPOL-Key
        const uint16_t ki = (p[e + 5] << 8) | p[e + 6];
        const bool ack = ki & 0x0080, mic = ki & 0x0100, sec = ki & 0x0200;
        if (ack && !mic) r.eapolMsg = 1;
        else if (mic && !ack && !sec) r.eapolMsg = 2;
        else if (ack && mic) r.eapolMsg = 3;
        else if (mic && sec) r.eapolMsg = 4;
        else r.eapolMsg = 1;
        if (r.eapolMsg == 1 && len >= e + 99) {
          const uint16_t kdl = (p[e + 97] << 8) | p[e + 98];
          r.pmkid = kdl > 0;
        }
      }
    }
  }
  ringHead = next;
}

// ---- table updates (main context) ----
SniffAp *findAp(const uint8_t *bssid) {
  for (int i = 0; i < apN; i++) if (macEq(aps[i].bssid, bssid)) return &aps[i];
  if (apN < SNIFF_MAX_APS) { SniffAp &a = aps[apN++]; memset(&a, 0, sizeof a); memcpy(a.bssid, bssid, 6); return &a; }
  // table full: replace the oldest
  int old = 0;
  for (int i = 1; i < apN; i++) if (aps[i].lastMs < aps[old].lastMs) old = i;
  SniffAp &a = aps[old]; memset(&a, 0, sizeof a); memcpy(a.bssid, bssid, 6); return &a;
}

SniffSta *findSta(const uint8_t *mac) {
  for (int i = 0; i < staN; i++) if (macEq(stas[i].mac, mac)) return &stas[i];
  if (staN < SNIFF_MAX_STAS) { SniffSta &s = stas[staN++]; memset(&s, 0, sizeof s); memcpy(s.mac, mac, 6); return &s; }
  int old = 0;
  for (int i = 1; i < staN; i++) if (stas[i].lastMs < stas[old].lastMs) old = i;
  SniffSta &s = stas[old]; memset(&s, 0, sizeof s); memcpy(s.mac, mac, 6); return &s;
}

bool isKnownAp(const uint8_t *mac) {
  for (int i = 0; i < apN; i++) if (macEq(aps[i].bssid, mac)) return true;
  return false;
}

void handle(const RawPkt &r) {
  const uint32_t now = millis();
  totals.packets++;
  secPackets++;
  if (r.channel >= 1 && r.channel <= SNIFF_CHANNELS) {
    uint16_t &count = totals.channelHistory[totals.sweepHead][r.channel - 1];
    if (count < UINT16_MAX) ++count;
  }

  if (r.type == 0) { // management
    totals.mgmt++;
    if (r.subtype == 8) { // beacon
      totals.beacons++;
      SniffAp *a = findAp(r.a3);
      a->channel = r.channel;
      a->rssi = r.rssi;
      a->beacons++;
      a->lastMs = now;
      a->hidden = (r.ssidLen == 0);
      a->auth = r.auth;
      if (r.ssidLen) memcpy(a->ssid, r.ssid, r.ssidLen + 1);
    } else if (r.subtype == 5) { // probe response (can recover hidden SSID)
      SniffAp *a = findAp(r.a3);
      a->channel = r.channel;
      a->rssi = r.rssi;
      a->lastMs = now;
      a->auth = r.auth;
      if (r.ssidLen) { memcpy(a->ssid, r.ssid, r.ssidLen + 1); a->hidden = false; }
    } else if (r.subtype == 4) { // probe request
      totals.probes++;
      SniffProbe *pr = nullptr;
      for (int i = 0; i < probeN; i++)
        if (macEq(probes[i].mac, r.a2) && strcmp(probes[i].ssid, r.ssid) == 0) { pr = &probes[i]; break; }
      if (!pr) {
        if (probeN < SNIFF_MAX_PROBES) pr = &probes[probeN++];
        else { int old = 0; for (int i = 1; i < probeN; i++) if (probes[i].lastMs < probes[old].lastMs) old = i; pr = &probes[old]; }
        memset(pr, 0, sizeof *pr);
        memcpy(pr->mac, r.a2, 6);
        memcpy(pr->ssid, r.ssid, r.ssidLen + 1);
      }
      pr->count++;
      pr->rssi = r.rssi;
      pr->lastMs = now;
    } else if (r.subtype == 12 || r.subtype == 10) { // deauth / disassoc
      totals.deauths++;
      secDeauth++;
      // newest first
      for (int i = SNIFF_MAX_DEAUTH - 1; i > 0; i--) deauths[i] = deauths[i - 1];
      SniffDeauth &d = deauths[0];
      memcpy(d.src, r.a2, 6);
      memcpy(d.dst, r.a1, 6);
      d.channel = r.channel;
      d.reason = r.reason;
      d.rssi = r.rssi;
      d.disassoc = (r.subtype == 10);
      d.ms = now;
      if (deauthN < SNIFF_MAX_DEAUTH) deauthN++;
    }
  } else if (r.type == 2) { // data
    totals.data++;
    // transmitter (a2) that isn't an AP = a client station
    if (!macZero(r.a2) && !(r.a2[0] & 0x01) && !isKnownAp(r.a2)) {
      SniffSta *s = findSta(r.a2);
      s->rssi = r.rssi;
      s->pkts++;
      s->lastMs = now;
      if (!(r.a1[0] & 0x01)) memcpy(s->ap, r.a1, 6); // unicast peer = its AP
    }
    if (r.eapolMsg) {
      totals.eapol++;
      for (int i = SNIFF_MAX_EAPOL - 1; i > 0; i--) eapols[i] = eapols[i - 1];
      SniffEapol &e = eapols[0];
      // AP is whichever of a1/a3 looks like the BSSID; sta is the other.
      memcpy(e.bssid, r.a3, 6);
      memcpy(e.sta, (r.eapolMsg & 1) ? r.a1 : r.a2, 6); // M1/M3 AP->STA
      e.msg = r.eapolMsg;
      e.pmkid = r.pmkid;
      e.ms = now;
      if (eapolN < SNIFF_MAX_EAPOL) eapolN++;
    }
  } else {
    totals.ctrl++;
  }
}

void setChannel(int ch) {
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  curChannel = ch;
}

} // namespace

void sniffStart() {
  if (running) return;
  sniffReset();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA |
                                                     WIFI_PROMIS_FILTER_MASK_CTRL};
  esp_wifi_set_promiscuous_filter(&filter);
  esp_wifi_set_promiscuous_rx_cb(&onRx);
  esp_wifi_set_promiscuous(true);
  curChannel = lockChannel ? lockChannel : 1;
  setChannel(curChannel);
  running = true;
  lastHop = lastSample = millis();
  Serial.println("sniff: started (promiscuous)");
}

void sniffStop() {
  if (!running) return;
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_OFF);
  running = false;
  Serial.println("sniff: stopped");
}

bool sniffRunning() { return running; }

void sniffSetChannel(int ch) {
  lockChannel = (ch >= 1 && ch <= 13) ? ch : 0;
  if (running && lockChannel) setChannel(lockChannel);
}

int sniffChannel() { return curChannel; }
bool sniffHopping() { return lockChannel == 0; }

void sniffReset() {
  ringTail = ringHead;
  memset(&totals, 0, sizeof totals);
  apN = staN = probeN = deauthN = eapolN = 0;
  secPackets = secDeauth = 0;
}

void sniffPoll() {
  if (!running) return;
  // drain the ring
  while (ringTail != ringHead) {
    handle(ring[ringTail]);
    ringTail = (ringTail + 1) % RING;
  }
  const uint32_t now = millis();
  // hop channels
  if (lockChannel == 0 && now - lastHop >= 240) {
    lastHop = now;
    int ch = curChannel + 1;
    if (ch > SNIFF_CHANNELS) {
      ch = 1;
      ++totals.sweeps;
      totals.sweepHead = (totals.sweepHead + 1) % SNIFF_SWEEPS;
      if (totals.sweeps == SNIFF_SWEEPS) {
        // Keep one slot for the sweep currently being collected.
        --totals.sweeps;
      }
      memset(totals.channelHistory[totals.sweepHead], 0, sizeof totals.channelHistory[0]);
    }
    setChannel(ch);
  }
  // rate sample (~250 ms)
  if (now - lastSample >= 250) {
    lastSample = now;
    totals.sampleHead = (totals.sampleHead + 1) % SNIFF_RATE;
    totals.pktRate[totals.sampleHead] = secPackets > 65535 ? 65535 : secPackets;
    totals.deauthRate[totals.sampleHead] = secDeauth > 65535 ? 65535 : secDeauth;
    secPackets = 0;
    secDeauth = 0;
  }
}

const SniffTotals &sniffTotals() { return totals; }
int sniffApCount() { return apN; }
const SniffAp &sniffApAt(int i) { return aps[i]; }
int sniffStaCount() { return staN; }
const SniffSta &sniffStaAt(int i) { return stas[i]; }
int sniffProbeCount() { return probeN; }
const SniffProbe &sniffProbeAt(int i) { return probes[i]; }
int sniffDeauthCount() { return deauthN; }
const SniffDeauth &sniffDeauthAt(int i) { return deauths[i]; }
int sniffEapolCount() { return eapolN; }
const SniffEapol &sniffEapolAt(int i) { return eapols[i]; }

const char *sniffAuthName(uint8_t auth) {
  static const char *n[] = {"Open", "WEP", "WPA", "WPA2", "WPA2/3", "WPA3", "Enterprise"};
  return auth < 7 ? n[auth] : "?";
}

void sniffFormatMac(const uint8_t m[6], char *out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

bool sniffIsPwnagotchi(const char *ssid) {
  // Pwnagotchi beacons carry a JSON blob as the SSID.
  return ssid[0] == '{' && (strstr(ssid, "\"name\"") || strstr(ssid, "\"pwnd\"") || strstr(ssid, "\"grid\""));
}

// A small, built-in OUI → vendor table (first three MAC bytes).
struct Oui { uint8_t p[3]; const char *name; };
static const Oui OUIS[] = {
    {{0x00, 0x17, 0xF2}, "Apple"},   {{0x3C, 0x22, 0xFB}, "Apple"},  {{0xA4, 0x83, 0xE7}, "Apple"},
    {{0xDC, 0xA6, 0x32}, "RaspPi"},  {{0xB8, 0x27, 0xEB}, "RaspPi"}, {{0xE4, 0x5F, 0x01}, "RaspPi"},
    {{0x24, 0x0A, 0xC4}, "Espressif"}, {{0x7C, 0xDF, 0xA1}, "Espressif"}, {{0x08, 0x3A, 0xF2}, "Espressif"},
    {{0xA0, 0x20, 0xA6}, "Espressif"}, {{0xFC, 0xF5, 0xC4}, "Espressif"},
    {{0x50, 0x02, 0x91}, "Samsung"}, {{0x8C, 0x77, 0x12}, "Samsung"}, {{0x1C, 0x62, 0xB8}, "Samsung"},
    {{0x00, 0x1A, 0x11}, "Google"},  {{0x3C, 0x5A, 0xB4}, "Google"}, {{0xF4, 0xF5, 0xD8}, "Google"},
    {{0x44, 0x65, 0x0D}, "Amazon"},  {{0xFC, 0xA1, 0x83}, "Amazon"}, {{0x68, 0x37, 0xE9}, "Amazon"},
    {{0x50, 0xC7, 0xBF}, "TP-Link"}, {{0x14, 0xCC, 0x20}, "TP-Link"}, {{0xB0, 0x4E, 0x26}, "TP-Link"},
    {{0x9C, 0xD6, 0x43}, "Netgear"}, {{0x20, 0xE5, 0x2A}, "Netgear"},
    {{0x00, 0x1D, 0x7E}, "Cisco"},   {{0x00, 0x40, 0x96}, "Cisco"},
    {{0xAC, 0x9E, 0x17}, "Asus"},    {{0x2C, 0xFD, 0xA1}, "Asus"},
    {{0x28, 0x6C, 0x07}, "Xiaomi"},  {{0x64, 0x09, 0x80}, "Xiaomi"},
    {{0x18, 0x68, 0xCB}, "Huawei"},  {{0x00, 0xE0, 0x4C}, "Realtek"},
    {{0x00, 0x50, 0xF2}, "Microsoft"}, {{0xD8, 0x3A, 0xDD}, "RaspPi"},
};

const char *sniffVendor(const uint8_t mac[6]) {
  if (mac[0] & 0x02) return "Random"; // locally administered = randomized MAC
  for (const Oui &o : OUIS)
    if (o.p[0] == mac[0] && o.p[1] == mac[1] && o.p[2] == mac[2]) return o.name;
  return "";
}
