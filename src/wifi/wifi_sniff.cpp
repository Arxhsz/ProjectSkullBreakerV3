// Project Skull Breaker v3 — passive 802.11 sniffer engine. See wifi_sniff.h.
// Receives only (promiscuous mode); never transmits.

#include "wifi_sniff.h"
#include <esp_heap_caps.h>
#include <atomic>
#include <math.h>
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

// ---- raw-frame capture ring (PSRAM), SPSC: callback writes, app drains ----
constexpr int CAP_RING = 128;
CapFrame *capRing = nullptr;
std::atomic<bool> captureOn{false};
volatile uint16_t capHead = 0, capTail = 0;
volatile uint32_t capDropped = 0;

bool running = false;
int lockChannel = 0;       // 0 = hop
int curChannel = 1;
int hopChannel = 1;
WifiChannelRange channelRange{1, 11};
uint16_t visitedChannels = 0;
uint32_t lastHop = 0, lastSample = 0;
uint32_t secPackets = 0, secDeauth = 0;
constexpr uint32_t WATERFALL_PERIOD = 50;
constexpr uint32_t WATERFALL_DWELL = 120;
WaterfallHistory waterfall{};
bool waterfallActive = false;
uint32_t lastWaterfall = 0;
uint16_t visitPackets = 0, samplePackets = 0;
int8_t visitRssi = -100;
float channelField[WIFI_MAX_CHANNEL];
constexpr uint32_t OBSERVATION_INTERVAL = 120;
constexpr int OBSERVATION_SLOTS = WIFI_OBSERVATION_MS / OBSERVATION_INTERVAL + 1;
struct ChannelVisit {
  uint32_t end, frames;
  uint16_t dwell;
  uint8_t channel;
};
std::atomic<bool> observeChannels{};
std::atomic<uint32_t> receivedByChannel[WIFI_MAX_CHANNEL + 1]{};
ChannelVisit visits[OBSERVATION_SLOTS];
int visitHead, visitCount, observedChannel;
uint32_t observationSince;

void finishObservation(uint32_t now) {
  if (!observeChannels.load(std::memory_order_relaxed) || !observedChannel) return;
  const uint32_t elapsed = now - observationSince;
  if (!elapsed) return;
  auto &counter = receivedByChannel[observedChannel];
  visits[visitHead] = {now, counter.exchange(0, std::memory_order_relaxed),
                      static_cast<uint16_t>(min<uint32_t>(elapsed, UINT16_MAX)),
                      static_cast<uint8_t>(observedChannel)};
  visitHead = (visitHead + 1) % OBSERVATION_SLOTS;
  if (visitCount < OBSERVATION_SLOTS) ++visitCount;
  observationSince = now;
}

void appendWaterfall(uint32_t now) {
  const uint32_t elapsed = now - lastWaterfall;
  const int current = curChannel - 1;
  float &field = channelField[current];
  if (visitPackets) {
    int apsOnChannel = 0;
    for (int i = 0; i < sniffApCount(); ++i) apsOnChannel += sniffApAt(i).channel == curChannel;
    const float rate = samplePackets * 1000.0f / elapsed;
    const float observed = fminf(255.f, log1pf(rate) * 27.f +
        fmaxf(0.f, visitRssi + 100.f) * 0.48f + apsOnChannel * 2.5f);
    const float amount = observed >= field ? 0.82f : 0.58f;
    field += (observed - field) * amount;
  } else if (now - lastHop >= WATERFALL_DWELL * 3 / 4) {
    field = 0;
  }
  samplePackets = 0;
  lastWaterfall = now;

  float strongest = 1.f;
  for (float activity : channelField) strongest = fmaxf(strongest, activity);
  const float gain = strongest < 38.f ? 2.2f : strongest < 90.f ? 1.55f : 1.15f;
  auto &row = waterfall.rows[waterfall.head];
  for (int x = 0; x < WATERFALL_WIDTH; ++x) {
    const float position = channelRange.first + (channelRange.last - channelRange.first) *
        static_cast<float>(x) / (WATERFALL_WIDTH - 1);
    float combined = 0.f, peak = 0.f;
    for (int channel = channelRange.first; channel <= channelRange.last; ++channel) {
      const float distance = fabsf(position - channel) / 1.72f;
      if (distance >= 1.f || !channelField[channel - 1]) continue;
      const float weight = 1.f - distance * distance;
      const float lobe = channelField[channel - 1] * weight * weight;
      combined += lobe * 0.48f;
      peak = fmaxf(peak, lobe);
    }
    row[x] = static_cast<uint8_t>(fminf(255.f, (peak + combined) * gain + 0.5f));
  }
  waterfall.head = (waterfall.head + 1) % WATERFALL_ROWS;
  if (waterfall.count < WATERFALL_ROWS) ++waterfall.count;
}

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

// Read only the Authentication and Key Management selector list. Cipher
// selectors share the RSN OUI, so searching the entire IE is ambiguous.
uint8_t rsnAuth(const uint8_t *ie, int size) {
  if (size < 8) return AUTH_UNKNOWN;
  const int pairwise = ie[6] | (ie[7] << 8);
  if (pairwise > (size - 8) / 4) return AUTH_UNKNOWN;
  const int offset = 8 + pairwise * 4;
  if (size - offset < 2) return AUTH_UNKNOWN;
  const int count = ie[offset] | (ie[offset + 1] << 8);
  if (count > (size - offset - 2) / 4) return AUTH_UNKNOWN;
  bool psk = false, sae = false, enterprise = false, owe = false;
  for (int i = 0; i < count; ++i) {
    const uint8_t *suite = ie + offset + 2 + i * 4;
    if (suite[0] != 0 || suite[1] != 0x0F || suite[2] != 0xAC) continue;
    switch (suite[3]) {
      case 2: case 4: case 6: psk = true; break;
      case 8: case 9: sae = true; break;
      case 1: case 3: case 5: case 11: case 12: case 13: enterprise = true; break;
      case 18: owe = true; break;
    }
  }
  if (sae) return psk ? AUTH_TRANSITION : AUTH_WPA3;
  if (enterprise) return AUTH_ENTERPRISE;
  if (owe) return AUTH_OWE;
  return psk ? AUTH_WPA2 : AUTH_UNKNOWN;
}

uint8_t authFromBeacon(const uint8_t *p, int len) {
  if (len < 36) return AUTH_UNKNOWN;
  bool wpa = false;
  for (int o = 36; o + 2 <= len;) {
    const uint8_t id = p[o], size = p[o + 1];
    const uint8_t *ie = p + o + 2;
    if (o + 2 + size > len) return AUTH_UNKNOWN;
    if (id == 48) return rsnAuth(ie, size);
    if (id == 221 && size >= 4 && ie[0] == 0 && ie[1] == 0x50 &&
        ie[2] == 0xF2 && ie[3] == 1) wpa = true;
    o += 2 + size;
  }
  if (wpa) return AUTH_WPA;
  return (p[34] & 0x10) ? AUTH_WEP : AUTH_OPEN;
}

void onRx(void *buf, wifi_promiscuous_pkt_type_t ptype) {
  const wifi_promiscuous_pkt_t *pkt = (const wifi_promiscuous_pkt_t *)buf;
  const uint8_t *p = pkt->payload;
  const int len = pkt->rx_ctrl.sig_len;
  const int rxChannel = pkt->rx_ctrl.channel;
  if (observeChannels.load(std::memory_order_relaxed) && ptype != WIFI_PKT_MISC &&
      !pkt->rx_ctrl.rx_state && rxChannel >= 1 && rxChannel <= WIFI_MAX_CHANNEL)
    receivedByChannel[rxChannel].fetch_add(1, std::memory_order_relaxed);
  // Raw capture: copy every frame type (mgmt/data/ctrl), minus its FCS.
  if (captureOn.load(std::memory_order_relaxed) && capRing && len >= 4) {
    const uint16_t next = (capHead + 1) % CAP_RING;
    if (next == capTail) { capDropped = capDropped + 1; }
    else {
      CapFrame &c = capRing[capHead];
      c.ms = millis();
      c.len = uint16_t(len - 4); // strip FCS
      c.caplen = c.len < CAP_SNAPLEN ? c.len : uint16_t(CAP_SNAPLEN);
      c.channel = uint8_t(rxChannel);
      c.rssi = pkt->rx_ctrl.rssi;
      const uint16_t fc = p[0] | (p[1] << 8);
      c.type = (fc >> 2) & 3;
      c.subtype = (fc >> 4) & 0xF;
      memset(c.a1, 0, 6);
      memset(c.a2, 0, 6);
      if (len >= 10) memcpy(c.a1, p + 4, 6);
      if (len >= 16) memcpy(c.a2, p + 10, 6);
      memcpy(c.buf, p, c.caplen);
      capHead = next;
    }
  }
  if (len < 24) return;
  const uint16_t next = (ringHead + 1) % RING;
  if (next == ringTail) { dropped = dropped + 1; return; }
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
  r.auth = AUTH_UNKNOWN;
  r.eapolMsg = 0;
  r.pmkid = false;

  if (r.type == 0) { // management
    if (r.subtype == 8 || r.subtype == 5) { // beacon / probe response: SSID at 36
      if (len > 38 && p[36] == 0) {
        uint8_t sl = p[37];
        if (sl > 32) sl = 32;
        if (38 + sl <= len) { memcpy(r.ssid, p + 38, sl); r.ssid[sl] = 0; r.ssidLen = sl; }
      }
      r.auth = authFromBeacon(p, len - 4); // sig_len includes the FCS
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
  if (waterfallActive && r.channel == curChannel) {
    if (samplePackets < UINT16_MAX) ++samplePackets;
    if (visitPackets < UINT16_MAX) ++visitPackets;
    if (r.rssi > visitRssi) visitRssi = r.rssi;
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
  if (esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE) != ESP_OK) {
    Serial.printf("sniff: could not tune channel %d\n", ch);
    return;
  }
  curChannel = ch;
  if (observeChannels.load(std::memory_order_relaxed) && observedChannel != ch) {
    receivedByChannel[ch].exchange(0, std::memory_order_relaxed);
    observedChannel = ch;
    observationSince = millis();
  }
  const uint16_t bit = 1u << ch;
  if (visitedChannels & bit) return;
  visitedChannels |= bit;
  const uint16_t fullRange = (1u << (channelRange.last + 1)) - (1u << channelRange.first);
  if (visitedChannels == fullRange)
    Serial.printf("sniff: visited channels %d-%d\n", channelRange.first, channelRange.last);
}

} // namespace

void sniffStart(bool showWaterfall, bool channelComparison) {
  if (running) return;
  observeChannels.store(channelComparison, std::memory_order_relaxed);
  if (showWaterfall && !waterfall.rows) {
    waterfall.rows = static_cast<uint8_t (*)[WATERFALL_WIDTH]>(
        heap_caps_malloc(WATERFALL_ROWS * WATERFALL_WIDTH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  }
  waterfallActive = showWaterfall && waterfall.rows;
  sniffReset();
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  channelRange = wifiDriverChannels();
  visitedChannels = 0;
  esp_wifi_set_promiscuous(false);
  wifi_promiscuous_filter_t filter = {.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA |
                                                     WIFI_PROMIS_FILTER_MASK_CTRL};
  esp_wifi_set_promiscuous_filter(&filter);
  esp_wifi_set_promiscuous_rx_cb(&onRx);
  esp_wifi_set_promiscuous(true);
  if (!channelRange.contains(lockChannel)) lockChannel = 0;
  curChannel = hopChannel = lockChannel ? lockChannel : channelRange.first;
  setChannel(hopChannel);
  running = true;
  lastHop = lastSample = lastWaterfall = millis();
  Serial.println("sniff: started (promiscuous)");
}

void sniffStop() {
  if (!running) return;
  observeChannels.store(false, std::memory_order_relaxed);
  esp_wifi_set_promiscuous(false);
  WiFi.mode(WIFI_OFF);
  running = false;
  Serial.println("sniff: stopped");
}

bool sniffRunning() { return running; }

bool sniffCaptureBegin() {
  if (!capRing)
    capRing = static_cast<CapFrame *>(
        heap_caps_malloc(sizeof(CapFrame) * CAP_RING, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!capRing) return false;
  capTail = 0;
  capHead = 0;
  capDropped = 0;
  captureOn.store(true, std::memory_order_relaxed);
  return true;
}

// Call after sniffStop() (promiscuous off) so the callback can't touch the ring.
void sniffCaptureEnd() {
  captureOn.store(false, std::memory_order_relaxed);
  if (capRing) {
    heap_caps_free(capRing);
    capRing = nullptr;
  }
  capTail = 0;
  capHead = 0;
}

bool sniffCapturePull(CapFrame &out) {
  if (!capRing || capTail == capHead) return false;
  out = capRing[capTail];
  capTail = (capTail + 1) % CAP_RING;
  return true;
}

uint32_t sniffCaptureDropped() { return capDropped; }

void sniffSetChannel(int ch) {
  lockChannel = (running ? channelRange.contains(ch) : ch >= 1 && ch <= WIFI_MAX_CHANNEL) ? ch : 0;
  if (running && lockChannel) {
    finishObservation(millis());
    setChannel(lockChannel);
  }
}

int sniffChannel() { return curChannel; }
WifiChannelRange sniffChannels() { return channelRange; }
bool sniffHopping() { return lockChannel == 0; }

void sniffReset() {
  ringTail = ringHead;
  memset(&totals, 0, sizeof totals);
  apN = staN = probeN = deauthN = eapolN = 0;
  secPackets = secDeauth = 0;
  waterfall.head = waterfall.count = 0;
  memset(channelField, 0, sizeof channelField);
  visitPackets = samplePackets = 0;
  visitRssi = -100;
  visitHead = visitCount = 0;
  observationSince = millis();
  for (auto &counter : receivedByChannel) counter.store(0, std::memory_order_relaxed);
  if (!running) observedChannel = 0;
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
  const bool hop = lockChannel == 0 && now - lastHop >= (waterfallActive ? WATERFALL_DWELL : 240U);
  if (waterfallActive && (now - lastWaterfall >= WATERFALL_PERIOD || hop) && now != lastWaterfall)
    appendWaterfall(now);
  if (observedChannel && (hop || now - observationSince >= OBSERVATION_INTERVAL))
    finishObservation(now);
  if (hop) {
    lastHop = now;
    hopChannel = channelRange.next(hopChannel);
    visitPackets = 0;
    visitRssi = -100;
    setChannel(hopChannel);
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

void sniffChannelObservations(WifiChannelObservation (&out)[WIFI_MAX_CHANNEL + 1]) {
  for (auto &channel : out) channel = {};
  const uint32_t now = millis();
  for (int i = 0; i < visitCount; ++i) {
    const auto &visit = visits[(visitHead + OBSERVATION_SLOTS - 1 - i) % OBSERVATION_SLOTS];
    const uint32_t age = now - visit.end;
    if (age >= WIFI_OBSERVATION_MS) break;
    const uint32_t dwell = min<uint32_t>(visit.dwell, WIFI_OBSERVATION_MS - age);
    auto &channel = out[visit.channel];
    channel.frames += (static_cast<uint64_t>(visit.frames) * dwell + visit.dwell / 2) / visit.dwell;
    channel.listenMs += dwell;
  }
}

const SniffTotals &sniffTotals() { return totals; }
const WaterfallHistory &sniffWaterfall() { return waterfall; }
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
  static const char *const names[AUTH_COUNT] = {
      "Open", "WEP", "WPA", "WPA2", "WPA2/3", "WPA3", "Enterprise", "OWE", "Unknown"};
  return names[auth < AUTH_COUNT ? static_cast<SniffAuth>(auth) : AUTH_UNKNOWN];
}

void sniffFormatMac(const uint8_t m[6], char *out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

bool sniffIsPwnagotchi(const char *ssid) {
  // Pwnagotchi beacons carry a JSON blob as the SSID.
  return ssid[0] == '{' && (strstr(ssid, "\"name\"") || strstr(ssid, "\"pwnd\"") || strstr(ssid, "\"grid\""));
}
