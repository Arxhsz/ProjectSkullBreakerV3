#pragma once
#include <stdint.h>
#include "wifi_waterfall.h"

constexpr int BLE_DEVICE_LIMIT = 64;
constexpr int BLE_RATE_SAMPLES = 64;
constexpr int BLE_SERVICE_LIMIT = 8;
constexpr int BLE_SIGNAL_SAMPLES = 24;
constexpr int8_t BLE_SIGNAL_MISSING = 127;
constexpr uint16_t BLE_NO_COMPANY = 0xFFFF;

enum class BleSurveyStatus : uint8_t { Starting, Listening, Failed };

struct BleAdvertiser {
  uint8_t address[6];
  uint8_t addressType;
  int8_t rssi;
  int8_t peakRssi;
  int16_t smoothedRssi; // eighths of a dBm
  bool connectable;
  char name[30];
  uint16_t company;
  uint16_t service;
  uint8_t serviceWidth, serviceCount;
  uint16_t services16[BLE_SERVICE_LIMIT];
  uint32_t reports;
  uint32_t lastSeen, lastSignalSeen;
  int8_t signalHistory[BLE_SIGNAL_SAMPLES];
};

struct BleSurveyTotals {
  uint32_t reports;
  uint32_t dropped;
  uint16_t rate[BLE_RATE_SAMPLES];
  uint8_t head;
};

void bleSurveyStart(bool waterfall = false);
const WaterfallHistory &bleSurveyWaterfall();
void bleSurveyStop();
void bleSurveyPoll();
void bleSurveyReset();
BleSurveyStatus bleSurveyStatus();
const BleSurveyTotals &bleSurveyTotals();
int bleSignalHistoryHead();
int bleAdvertiserCount();
const BleAdvertiser &bleAdvertiserAt(int index);
const BleAdvertiser *bleFindAdvertiser(const uint8_t address[6], uint8_t type);
bool bleAdvertiserIsRandom(const BleAdvertiser &device);

// --- Raw advertising capture (feeds the BLE capture app -> PCAP/CSV) ---
// Passive scanning hands up the real AdvA, address type, event type, RSSI and
// the real advertising-data bytes, but NOT the raw link-layer frame (the
// controller validated and stripped the access-address + CRC). The capture app
// rebuilds a BLE LL advertising PDU around this real data so Wireshark can
// dissect it; that reconstruction is clearly labeled. Receive-only.
constexpr int BLE_CAP_SNAP = 31; // legacy AdvData max
struct BleCapFrame {
  uint32_t ms;
  int8_t rssi;
  uint8_t addrType;   // 0 public, 1 random (per NimBLE ble_addr_t.type)
  uint8_t eventType;  // BLE_HCI_ADV_RPT_EVTYPE_*
  uint8_t addr[6];    // AdvA, on-air order (little-endian)
  uint8_t len;        // AdvData length
  uint8_t buf[BLE_CAP_SNAP];
};
// --- Advertising TX (attack screens) ---
// Starts the NimBLE host once, cancels scanning, and advertises raw AD data.
// `addr` is in display order (MSB first); it is reversed for NimBLE.
bool bleHostStart();
bool bleAdvStart(const uint8_t *data, uint8_t len, const uint8_t addr[6],
                 bool connectable, uint16_t intervalMs);
// Like bleAdvStart but also sets the scan-response payload. iOS only lists a
// device under Settings > Bluetooth when the name / service UUIDs come back in
// the scan response, so the BLE beacon spam uses this for its iOS-visible modes.
bool bleAdvStartScan(const uint8_t *adv, uint8_t advLen, const uint8_t *scan, uint8_t scanLen,
                     const uint8_t addr[6], bool connectable, uint16_t intervalMs);
// Like bleAdvStart but uses the address bytes exactly as given (only forcing
// the static-random top bits of the MSB, which the controller requires). Use
// when the address carries data, e.g. an OpenHaystack / Find My key, where
// bleAdvStart's unicast-bit clearing would corrupt the key material.
bool bleAdvStartExact(const uint8_t *data, uint8_t len, const uint8_t addr[6],
                      bool connectable, uint16_t intervalMs);
void bleAdvStop();
bool bleAdvActive();
bool bleCaptureBegin();
void bleCaptureEnd();
bool bleCapturePull(BleCapFrame &out);
uint32_t bleCaptureDropped();
