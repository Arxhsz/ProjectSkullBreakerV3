// Project Skull Breaker v3 — passive 802.11 sniffer engine (2.4 GHz).
//
// Puts the ESP32 radio in promiscuous (monitor) mode and PARSES frames it
// overhears. It transmits nothing. One engine feeds every passive WiFi
// sniffer screen (probe requests, beacons, stations, deauth detector,
// packet monitor, EAPOL/PMKID, pwnagotchi, security, vendor): each screen
// is just a view over the tables and counters below.
//
// The promiscuous callback runs in the WiFi task, so it only copies a
// compact record into a lock-free ring; sniffPoll() (called from the main
// loop) drains the ring and updates the tables.
#pragma once
#include "wifi_waterfall.h"
#include <stdint.h>
#include "wifi_channels.h"

constexpr int SNIFF_MAX_APS = 64;
constexpr int SNIFF_MAX_STAS = 64;
constexpr int SNIFF_MAX_PROBES = 48;
constexpr int SNIFF_MAX_DEAUTH = 24;
constexpr int SNIFF_MAX_EAPOL = 24;
constexpr int SNIFF_RATE = 64; // rate-graph samples (one per ~250 ms)
enum SniffAuth : uint8_t {
  AUTH_OPEN, AUTH_WEP, AUTH_WPA, AUTH_WPA2, AUTH_TRANSITION, AUTH_WPA3,
  AUTH_ENTERPRISE, AUTH_OWE, AUTH_UNKNOWN, AUTH_COUNT
};

struct SniffAp {
  uint8_t bssid[6];
  char ssid[33];
  uint8_t channel;
  int8_t rssi;
  uint8_t auth;      // SniffAuth
  bool hidden;
  uint16_t beacons;
  uint32_t lastMs;
};

struct SniffSta {
  uint8_t mac[6];
  uint8_t ap[6];     // BSSID it was seen talking to (00 = unknown)
  int8_t rssi;
  uint16_t pkts;
  uint32_t lastMs;
};

struct SniffProbe {
  char ssid[33];     // network the device is looking for ("" = broadcast)
  uint8_t mac[6];
  int8_t rssi;
  uint16_t count;
  uint32_t lastMs;
};

struct SniffDeauth {
  uint8_t src[6], dst[6];
  uint8_t channel, reason;
  int8_t rssi;
  bool disassoc;
  uint32_t ms;
};

struct SniffEapol {
  uint8_t bssid[6], sta[6];
  uint8_t msg;       // 1..4 (EAPOL-Key message number)
  bool pmkid;        // M1 carried a PMKID
  uint32_t ms;
};

// Live totals since the last sniffStart().
struct SniffTotals {
  uint32_t packets, mgmt, data, ctrl, beacons, probes, deauths, eapol;
  uint16_t pktRate[SNIFF_RATE];   // packets per sample, newest last
  uint16_t deauthRate[SNIFF_RATE];
  uint8_t sampleHead;             // index just written
};

constexpr uint32_t WIFI_OBSERVATION_MS = 60000;
struct WifiChannelObservation { uint32_t frames, listenMs; };

void sniffStart(bool waterfall = false, bool channelComparison = false);
void sniffChannelObservations(WifiChannelObservation (&out)[WIFI_MAX_CHANNEL + 1]);
void sniffStop();
bool sniffRunning();
void sniffSetChannel(int ch); // 0 = hop across the driver range, else lock to ch
WifiChannelRange sniffChannels();
int sniffChannel();           // current channel (hopping: the live one)
bool sniffHopping();
void sniffPoll();             // main loop: drain ring, hop and sample rates
void sniffReset();            // clear all tables/counters (keeps running)

const SniffTotals &sniffTotals();
const WaterfallHistory &sniffWaterfall();
int sniffApCount();     const SniffAp &sniffApAt(int i);
int sniffStaCount();    const SniffSta &sniffStaAt(int i);
int sniffProbeCount();  const SniffProbe &sniffProbeAt(int i);
int sniffDeauthCount(); const SniffDeauth &sniffDeauthAt(int i); // newest first
int sniffEapolCount();  const SniffEapol &sniffEapolAt(int i);   // newest first

// --- Raw frame capture (feeds the Packet capture app -> PCAP/CSV) ---
// Independent of the parse tables above: while capture is on, the promiscuous
// callback also copies each raw 802.11 frame (minus its 4-byte FCS, up to
// CAP_SNAPLEN bytes) into a lock-free ring. Drain it from the main loop. This
// rides the same promiscuous engine, so channel hopping and radio teardown use
// the already-proven sniffStart()/sniffStop() path.
constexpr int CAP_SNAPLEN = 256;
struct CapFrame {
  uint32_t ms;
  uint16_t len;      // on-air length minus FCS
  uint16_t caplen;   // bytes stored in buf (<= CAP_SNAPLEN)
  uint8_t channel;
  int8_t rssi;
  uint8_t type, subtype;
  uint8_t a1[6], a2[6];
  uint8_t buf[CAP_SNAPLEN];
};
bool sniffCaptureBegin();              // alloc ring + enable; false = no memory
void sniffCaptureEnd();                // disable + free ring
bool sniffCapturePull(CapFrame &out);  // dequeue one frame; false if empty
uint32_t sniffCaptureDropped();        // frames dropped (ring full) since begin

const char *sniffAuthName(uint8_t auth);
void sniffFormatMac(const uint8_t m[6], char *out);
// True if a beacon SSID looks like a pwnagotchi advertisement (JSON).
bool sniffIsPwnagotchi(const char *ssid);
