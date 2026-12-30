#include "ble_sniff.h"
#include <Arduino.h>
#include <esp_heap_caps.h>
#include <esp_bt.h>
#include <atomic>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"

namespace {
constexpr uint32_t SAMPLE_MS = 250;
constexpr int QUEUE_SIZE = 48;
struct Report {
  uint8_t address[6];
  uint8_t addressType;
  int8_t rssi;
  bool connectable;
  char name[30];
  uint16_t company;
  uint16_t service;
  uint8_t serviceWidth, serviceCount;
  uint16_t services16[BLE_SERVICE_LIMIT];
  uint32_t receivedAt;
};

QueueHandle_t queue;
StaticQueue_t queueControl;
alignas(Report) uint8_t queueStorage[QUEUE_SIZE * sizeof(Report)];
std::atomic<bool> hostReady{false};
std::atomic<bool> scanEnded{false};
// Set by hostTask the moment nimble_port_run() returns. bleSurveyStop() waits
// on it before nimble_port_deinit(): nimble_port_stop() unblocks us while the
// host task is still inside run() (it releases the stop-sem just before the
// loop breaks), so deinitializing immediately would free the stack out from
// under the still-running host task and panic the whole device.
std::atomic<bool> hostRunExited{false};
std::atomic<uint32_t> dropped{0};
bool initialized = false;
BleSurveyStatus status = BleSurveyStatus::Starting;
uint32_t startedAt, lastSample, sampleReports, lastHistoryAt;
int signalHistoryHead;
constexpr uint32_t SIGNAL_SAMPLE_MS = 1000;
BleAdvertiser devices[BLE_DEVICE_LIMIT];
int deviceCount = 0;
BleSurveyTotals totals{};
WaterfallHistory waterfall{};
bool collectWaterfall;
uint16_t rssiCounts[71]{}; // -100 to -30 dBm

void saveWaterfall() {
  auto &row = waterfall.rows[waterfall.head];
  for (int x = 0; x < WATERFALL_WIDTH; ++x) {
    const int bin = x * 70 / (WATERFALL_WIDTH - 1);
    const int nearby = (bin > 0 ? rssiCounts[bin - 1] : 0) +
                       (bin < 70 ? rssiCounts[bin + 1] : 0);
    const int hits = rssiCounts[bin];
    row[x] = min(255, (hits ? 54 + 42 * hits : 0) + 12 * nearby);
  }
  memset(rssiCounts, 0, sizeof rssiCounts);
  waterfall.head = (waterfall.head + 1) % WATERFALL_ROWS;
  waterfall.count = min(waterfall.count + 1, WATERFALL_ROWS);
}

void rememberService(uint16_t id, uint16_t (&ids)[BLE_SERVICE_LIMIT], uint8_t &count) {
  if (count == BLE_SERVICE_LIMIT) return;
  for (int i = 0; i < count; ++i) if (ids[i] == id) return;
  ids[count++] = id;
}

void parseAdvertisement(Report &report, const uint8_t *data, int size) {
  for (int i = 0; i < size;) {
    int length = data[i++];
    if (!length || length > size - i) break;
    const uint8_t type = data[i++];
    const int fields = length - 1;
    const uint8_t *value = data + i;
    if ((type == 0x09 || (type == 0x08 && !report.name[0])) && fields) {
      const int n = min(fields, static_cast<int>(sizeof report.name) - 1);
      for (int j = 0; j < n; ++j)
        report.name[j] = value[j] >= 32 && value[j] <= 126 ? value[j] : '?';
      report.name[n] = 0;
    } else if (type == 0xFF && fields >= 2) {
      report.company = value[0] | (uint16_t(value[1]) << 8);
    } else if ((type == 0x02 || type == 0x03 || type == 0x16) && fields >= 2) {
      const int limit = type == 0x16 ? 2 : fields;
      for (int offset = 0; offset + 1 < limit; offset += 2) {
        const uint16_t id = value[offset] | (uint16_t(value[offset + 1]) << 8);
        rememberService(id, report.services16, report.serviceCount);
      }
      report.service = report.services16[0];
      report.serviceWidth = 16;
    } else if (!report.serviceWidth && (type == 0x04 || type == 0x05 || type == 0x20) && fields >= 4) {
      report.serviceWidth = 32;
    } else if (!report.serviceWidth && (type == 0x06 || type == 0x07 || type == 0x21) && fields >= 16) {
      report.serviceWidth = 128;
    }
    i += fields;
  }
}

// ---- raw advertising capture ring, SPSC: gapEvent writes, app drains ----
constexpr int BLE_CAP_RING = 96;
BleCapFrame bleCapRing[BLE_CAP_RING];
std::atomic<bool> bleCaptureOn{false};
volatile uint16_t bleCapHead = 0, bleCapTail = 0;
volatile uint32_t bleCapDropped = 0;

int gapEvent(ble_gap_event *event, void *) {
  if (event->type == BLE_GAP_EVENT_DISC_COMPLETE) {
    scanEnded.store(true);
    return 0;
  }
  if (event->type != BLE_GAP_EVENT_DISC) return 0;
  const auto &adv = event->disc;
  if (bleCaptureOn.load(std::memory_order_relaxed)) {
    const uint16_t next = (bleCapHead + 1) % BLE_CAP_RING;
    if (next == bleCapTail) { bleCapDropped = bleCapDropped + 1; }
    else {
      BleCapFrame &c = bleCapRing[bleCapHead];
      c.ms = millis();
      c.rssi = adv.rssi;
      c.addrType = adv.addr.type;
      c.eventType = adv.event_type;
      memcpy(c.addr, adv.addr.val, 6); // on-air (little-endian) order
      uint8_t n = adv.length_data;
      if (n > BLE_CAP_SNAP) n = BLE_CAP_SNAP;
      c.len = n;
      memcpy(c.buf, adv.data, n);
      bleCapHead = next;
    }
  }
  Report report{};
  report.receivedAt = millis();
  for (int i = 0; i < 6; ++i) report.address[i] = adv.addr.val[5 - i];
  report.addressType = adv.addr.type;
  report.rssi = adv.rssi;
  report.connectable = adv.event_type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND ||
                       adv.event_type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
  report.company = BLE_NO_COMPANY;
  parseAdvertisement(report, adv.data, adv.length_data);
  if (xQueueSend(queue, &report, 0) != pdTRUE) dropped.fetch_add(1);
  return 0;
}

void hostTask(void *) {
  nimble_port_run();            // returns once bleSurveyStop() posts the stop event
  hostRunExited.store(true);    // stack is no longer in use; safe to deinit it now
  nimble_port_freertos_deinit();  // deletes this task (does not touch NimBLE state)
}

int advertiserIndex(const uint8_t address[6], uint8_t type) {
  for (int i = 0; i < deviceCount; ++i)
    if (devices[i].addressType == type && memcmp(devices[i].address, address, 6) == 0) return i;
  return -1;
}

void record(const Report &report, uint32_t now) {
  if (!totals.reports) Serial.println("ble: receiving advertisements");
  ++totals.reports;
  ++sampleReports;
  int i = advertiserIndex(report.address, report.addressType);
  if (i < 0) {
    if (deviceCount < BLE_DEVICE_LIMIT) {
      i = deviceCount++;
    } else {
      i = 0;
      for (int j = 1; j < deviceCount; ++j)
        if (now - devices[j].lastSeen > now - devices[i].lastSeen) i = j;
    }
    devices[i] = {};
    memcpy(devices[i].address, report.address, 6);
    devices[i].addressType = report.addressType;
    devices[i].company = BLE_NO_COMPANY;
    devices[i].rssi = devices[i].peakRssi = BLE_SIGNAL_MISSING;
    memset(devices[i].signalHistory, BLE_SIGNAL_MISSING, sizeof devices[i].signalHistory);
  }
  BleAdvertiser &d = devices[i];
  if (report.name[0]) memcpy(d.name, report.name, sizeof d.name);
  if (report.company != BLE_NO_COMPANY) d.company = report.company;
  if (report.serviceWidth) {
    d.service = report.service;
    d.serviceWidth = report.serviceWidth;
  }
  for (int j = 0; j < report.serviceCount; ++j)
    rememberService(report.services16[j], d.services16, d.serviceCount);
  if (report.rssi != BLE_SIGNAL_MISSING) {
    const int sample = 8 * report.rssi;
    d.smoothedRssi = d.rssi == 127 ? sample : (3 * d.smoothedRssi + sample) / 4;
    d.rssi = report.rssi;
    d.lastSignalSeen = now;
    if (collectWaterfall) {
      auto &bin = rssiCounts[constrain(static_cast<int>(report.rssi), -100, -30) + 100];
      if (bin < 255) ++bin;
    }
    if (d.peakRssi == 127 || report.rssi > d.peakRssi) d.peakRssi = report.rssi;
  }
  d.connectable = report.connectable;
  d.lastSeen = now;
  ++d.reports;
}

void recordSignalHistory(uint32_t now) {
  const uint32_t steps = (now - lastHistoryAt) / SIGNAL_SAMPLE_MS;
  if (!steps) return;
  lastHistoryAt += steps * SIGNAL_SAMPLE_MS;
  const int skipped = min<uint32_t>(steps, BLE_SIGNAL_SAMPLES);
  for (int step = 1; step <= skipped; ++step) {
    signalHistoryHead = (signalHistoryHead + 1) % BLE_SIGNAL_SAMPLES;
    for (int i = 0; i < deviceCount; ++i) {
      auto &d = devices[i];
      const bool fresh = step == skipped && d.rssi != BLE_SIGNAL_MISSING &&
                         now - d.lastSignalSeen <= SIGNAL_SAMPLE_MS;
      d.signalHistory[signalHistoryHead] = fresh ? d.smoothedRssi / 8 : BLE_SIGNAL_MISSING;
    }
  }
}
}

// ---- advertising TX ------------------------------------------------------
// The ESP32-S3 radios default well below their ceiling.  Set the controller to
// its highest level for advertising so a popup reaches as far as the chip can.
static void bleSetMaxPower() {
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_DEFAULT, ESP_PWR_LVL_P9);
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P9);
}

static int advEvent(ble_gap_event *event, void *) {
  (void)event;
  return 0;
}

bool bleHostStart() {
  if (initialized) {
    for (int i = 0; i < 300 && !hostReady.load(); ++i) delay(10);
    return hostReady.load();
  }
  hostReady.store(false);
  if (nimble_port_init() != ESP_OK) return false;
  initialized = true;
  hostRunExited.store(false);
  ble_hs_cfg.sync_cb = [] { hostReady.store(true); bleSetMaxPower(); };
  ble_hs_cfg.reset_cb = [](int) { hostReady.store(false); scanEnded.store(true); };
  nimble_port_freertos_init(hostTask);
  for (int i = 0; i < 300 && !hostReady.load(); ++i) delay(10);
  if (hostReady.load()) bleSetMaxPower();
  return hostReady.load();
}

static bool bleAdvStartImpl(const uint8_t *data, uint8_t len,
                            const uint8_t *scan, uint8_t scanLen,
                            const uint8_t addr[6], bool connectable, uint16_t intervalMs,
                            bool exactAddr) {
  if (!bleHostStart()) return false;
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  if (ble_gap_adv_active()) ble_gap_adv_stop();
  if (data && len) {
    const int rc = ble_gap_adv_set_data(data, len);
    if (rc != 0) {
      Serial.printf("ble adv: set data rc=%d\n", rc);
      return false;
    }
  }
  // Scan response: cleared when none is given, so stale data from a previous
  // burst can never be attached to this advertisement.
  const int src = (scan && scanLen) ? ble_gap_adv_rsp_set_data(scan, scanLen)
                                    : ble_gap_adv_rsp_set_data(nullptr, 0);
  if (scan && scanLen && src != 0) Serial.printf("ble adv: set scan rsp rc=%d\n", src);
  // NimBLE takes the address little-endian (on-air order).  A static random
  // address needs the top two bits of the *MSB* (rnd[5]) set to 0b11; the
  // previous code set them on the LSB, so most starts were rejected and the
  // stack fell back to the fixed public address (no device churn, no popups).
  uint8_t rnd[6];
  if (addr) {
    for (int i = 0; i < 6; ++i) rnd[i] = addr[5 - i]; // display -> on-air
  } else {
    for (int i = 0; i < 6; ++i) rnd[i] = (uint8_t)esp_random();
  }
  if (!exactAddr) rnd[0] &= 0xFE;              // unicast (skip for key-derived addrs)
  rnd[5] = (uint8_t)((rnd[5] & 0x3F) | 0xC0);  // static random
  const int arc = ble_hs_id_set_rnd(rnd);
  ble_gap_adv_params advp{};
  advp.conn_mode = connectable ? BLE_GAP_CONN_MODE_UND : BLE_GAP_CONN_MODE_NON;
  advp.disc_mode = BLE_GAP_DISC_MODE_GEN;
  uint32_t units = (uint32_t)intervalMs * 8 / 5;
  if (units < 32) units = 32;
  if (units > 0x4000) units = 0x4000;
  advp.itvl_min = advp.itvl_max = (uint16_t)units;
  int rc = ble_gap_adv_start(BLE_OWN_ADDR_RANDOM, nullptr, BLE_HS_FOREVER,
                              &advp, advEvent, nullptr);
  if (rc != 0) {
    Serial.printf("ble adv: random start rc=%d, retry public\n", rc);
    rc = ble_gap_adv_start(BLE_OWN_ADDR_PUBLIC, nullptr, BLE_HS_FOREVER,
                           &advp, advEvent, nullptr);
  }
  if (rc != 0) {
    Serial.printf("ble adv: start rc=%d (rnd set %d)\n", rc, arc);
    return false;
  }
  static uint32_t starts = 0;
  if (starts < 3 || (starts % 10) == 0)
    Serial.printf("ble adv: up %s addr %02X:%02X:%02X:%02X:%02X:%02X (%s)\n",
                  connectable ? "conn" : "nonconn",
                  rnd[5], rnd[4], rnd[3], rnd[2], rnd[1], rnd[0],
                  addr ? "target" : "random");
  ++starts;
  return true;
}

bool bleAdvStart(const uint8_t *data, uint8_t len, const uint8_t addr[6],
                 bool connectable, uint16_t intervalMs) {
  return bleAdvStartImpl(data, len, nullptr, 0, addr, connectable, intervalMs, false);
}

bool bleAdvStartScan(const uint8_t *adv, uint8_t advLen, const uint8_t *scan, uint8_t scanLen,
                     const uint8_t addr[6], bool connectable, uint16_t intervalMs) {
  return bleAdvStartImpl(adv, advLen, scan, scanLen, addr, connectable, intervalMs, false);
}

bool bleAdvStartExact(const uint8_t *data, uint8_t len, const uint8_t addr[6],
                      bool connectable, uint16_t intervalMs) {
  return bleAdvStartImpl(data, len, nullptr, 0, addr, connectable, intervalMs, true);
}

void bleAdvStop() {
  if (initialized && ble_gap_adv_active()) ble_gap_adv_stop();
}

bool bleAdvActive() { return initialized && ble_gap_adv_active() != 0; }
void bleSurveyStart(bool showWaterfall) {
  if (showWaterfall && !waterfall.rows) waterfall.rows =
      static_cast<uint8_t (*)[WATERFALL_WIDTH]>(heap_caps_malloc(
          WATERFALL_ROWS * WATERFALL_WIDTH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  collectWaterfall = showWaterfall && waterfall.rows;
  if (!queue) queue = xQueueCreateStatic(QUEUE_SIZE, sizeof(Report), queueStorage, &queueControl);
  bleSurveyReset();
  scanEnded.store(false);
  status = BleSurveyStatus::Starting;
  startedAt = millis();
  if (initialized) return;
  hostReady.store(false);
  if (nimble_port_init() != ESP_OK) {
    status = BleSurveyStatus::Failed;
    return;
  }
  initialized = true;
  hostRunExited.store(false);
  ble_hs_cfg.sync_cb = [] { hostReady.store(true); };
  ble_hs_cfg.reset_cb = [](int) { hostReady.store(false); scanEnded.store(true); };
  nimble_port_freertos_init(hostTask);
}

void bleSurveyStop() {
  if (!initialized) return;
  // Release the NimBLE host so its ~70 KB is freed every time we leave a BLE
  // screen — otherwise it stays resident and the device runs low on RAM after
  // each BLE transmission.
  //
  // Tearing the host down naively is what used to crash the device after a busy
  // scan:
  //   assert failed: npl_freertos_eventq_remove npl_os_freertos.c:460
  // That assert fires inside nimble_port_deinit() only when the host's default
  // event queue is still *non-empty*: it drains and re-queues the backlog under
  // a per-call local mutex, so a full queue races the controller. The ordering
  // below removes the race without touching any transmit path:
  //   1. Stop both radio activities so the controller queues no new events.
  if (ble_gap_disc_active()) ble_gap_disc_cancel();
  if (ble_gap_adv_active()) ble_gap_adv_stop();
  //   2. While the host task is still inside nimble_port_run(), let it drain the
  //      events a busy scan piled up, so the queue is empty before teardown.
  delay(150);
  //   3. Stop the host task and wait for it to actually leave nimble_port_run().
  if (nimble_port_stop() != 0) {
    Serial.println("ble: port stop failed; host left resident");
    return;
  }
  for (int i = 0; i < 3000 && !hostRunExited.load(); ++i) delay(1);
  //   4. Let the host task finish deleting itself (nimble_port_freertos_deinit)
  //      so it can't tear down state concurrently with our port deinit.
  delay(20);
  nimble_port_deinit();       // frees the host allocation
  initialized = false;
  hostReady.store(false);
  Serial.println("ble: host released");
}

bool bleCaptureBegin() {
  bleCapTail = 0;
  bleCapHead = 0;
  bleCapDropped = 0;
  bleCaptureOn.store(true, std::memory_order_relaxed);
  return true;
}
// Call after bleSurveyStop() so the scan callback can't touch the ring.
void bleCaptureEnd() {
  bleCaptureOn.store(false, std::memory_order_relaxed);
  bleCapTail = 0;
  bleCapHead = 0;
}
bool bleCapturePull(BleCapFrame &out) {
  if (bleCapTail == bleCapHead) return false;
  out = bleCapRing[bleCapTail];
  bleCapTail = (bleCapTail + 1) % BLE_CAP_RING;
  return true;
}
uint32_t bleCaptureDropped() { return bleCapDropped; }

void bleSurveyPoll() {
  const uint32_t now = millis();
  if (scanEnded.exchange(false) && status == BleSurveyStatus::Listening) {
    status = BleSurveyStatus::Starting;
    startedAt = now;
  }
  if (status == BleSurveyStatus::Starting) {
    if (!hostReady.load()) {
      if (now - startedAt >= 3000) status = BleSurveyStatus::Failed;
      return;
    }
    ble_gap_disc_params params{};
    params.passive = 1;
    params.itvl = 96;
    params.window = 80;
    const int rc = ble_gap_disc(BLE_OWN_ADDR_PUBLIC, BLE_HS_FOREVER, &params, gapEvent, nullptr);
    status = rc == 0 ? BleSurveyStatus::Listening : BleSurveyStatus::Failed;
    Serial.printf("ble: passive scan result %d\n", rc);
  }
  if (status != BleSurveyStatus::Listening) return;
  Report report;
  for (int i = 0; i < QUEUE_SIZE && xQueueReceive(queue, &report, 0) == pdTRUE; ++i) record(report, report.receivedAt);
  recordSignalHistory(millis());
  totals.dropped = dropped.load();
  if (now - lastSample >= SAMPLE_MS) {
    const uint32_t elapsed = now - lastSample;
    totals.head = (totals.head + 1) % BLE_RATE_SAMPLES;
    totals.rate[totals.head] = min<uint32_t>(UINT16_MAX, sampleReports * 1000U / elapsed);
    if (collectWaterfall) saveWaterfall();
    lastSample = now;
    sampleReports = 0;
  }
}

void bleSurveyReset() {
  xQueueReset(queue);
  dropped.store(0);
  deviceCount = 0;
  totals = {};
  waterfall.head = waterfall.count = 0;
  memset(rssiCounts, 0, sizeof rssiCounts);
  lastHistoryAt = lastSample = millis();
  signalHistoryHead = BLE_SIGNAL_SAMPLES - 1;
  sampleReports = 0;
}

BleSurveyStatus bleSurveyStatus() { return status; }
const BleSurveyTotals &bleSurveyTotals() { return totals; }
int bleSignalHistoryHead() { return signalHistoryHead; }
int bleAdvertiserCount() { return deviceCount; }
const BleAdvertiser &bleAdvertiserAt(int index) { return devices[index]; }
const BleAdvertiser *bleFindAdvertiser(const uint8_t address[6], uint8_t type) {
  const int index = advertiserIndex(address, type);
  return index < 0 ? nullptr : &devices[index];
}
bool bleAdvertiserIsRandom(const BleAdvertiser &d) {
  return d.addressType == BLE_ADDR_RANDOM || d.addressType == BLE_ADDR_RANDOM_ID;
}

const WaterfallHistory &bleSurveyWaterfall() { return waterfall; }
