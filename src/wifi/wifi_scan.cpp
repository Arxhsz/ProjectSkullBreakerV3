// Project Skull Breaker v3 — WiFi scanning engine. See include/wifi_scan.h.

#include "wifi_scan.h"
#include <Arduino.h>
#include <SD.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>
#include "storage.h"

namespace {
WifiAp aps[WIFI_MAX_APS];
int apCount = 0;
uint32_t lastFullAt = 0, fullScans = 0;
int8_t targetRssi = 0;
uint8_t targetBssid[6];
enum class Kind : uint8_t { None, Full, Target } running = Kind::None;
bool radioOn = false;
WifiChannelRange scanChannels{1, 11};

int byRssi(const void *a, const void *b) {
  return ((const WifiAp *)b)->rssi - ((const WifiAp *)a)->rssi;
}
} // namespace

WifiChannelRange wifiDriverChannels() {
  wifi_country_t country{};
  if (esp_wifi_get_country(&country) != ESP_OK || !country.nchan ||
      country.schan < 1 || country.schan > WIFI_MAX_CHANNEL) return {1, 11};
  return {country.schan, min(WIFI_MAX_CHANNEL, country.schan + country.nchan - 1)};
}

WifiChannelRange wifiScanChannels() { return scanChannels; }

void wifiRadioOn() {
  if (radioOn) return;
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false); // never join anything: scanning only
  scanChannels = wifiDriverChannels();
  radioOn = true;
  Serial.println("wifi: radio on");
}

void wifiRadioOff() {
  if (!radioOn) return;
  WiFi.scanDelete();
  WiFi.mode(WIFI_OFF);
  radioOn = false;
  running = Kind::None;
  Serial.println("wifi: radio off");
}

bool wifiScanStart() {
  if (running != Kind::None) return running == Kind::Full;
  wifiRadioOn();
  // Channel zero scans every channel admitted by the driver.
  if (WiFi.scanNetworks(true, true, false, 120, 0) == WIFI_SCAN_FAILED) return false;
  running = Kind::Full;
  Serial.printf("wifi: scanning channels %d-%d\n", scanChannels.first, scanChannels.last);
  return true;
}

bool wifiScanTarget(const uint8_t bssid[6], uint8_t channel) {
  if (running != Kind::None) return false;
  wifiRadioOn();
  memcpy(targetBssid, bssid, 6);
  if (WiFi.scanNetworks(true, true, false, 90, channel, nullptr, targetBssid) == WIFI_SCAN_FAILED) return false;
  running = Kind::Target;
  return true;
}

bool wifiScanning() { return running != Kind::None; }

WifiScanState wifiScanPoll() {
  if (running == Kind::None) return WifiScanState::Idle;
  int16_t n = WiFi.scanComplete();
  // The Arduino driver reads its done and scanning flags separately. A
  // completion between those reads can look like a failure for one poll.
  if (n == WIFI_SCAN_FAILED) n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return WifiScanState::Running;
  const Kind was = running;
  running = Kind::None;
  if (n < 0) {
    Serial.printf("wifi: scan failed (%d)\n", n);
    return WifiScanState::Failed;
  }
  if (was == Kind::Full) {
    apCount = 0;
    for (int i = 0; i < n && apCount < WIFI_MAX_APS; i++) {
      WifiAp &a = aps[apCount++];
      snprintf(a.ssid, sizeof a.ssid, "%s", WiFi.SSID(i).c_str());
      memcpy(a.bssid, WiFi.BSSID(i), 6);
      a.channel = (uint8_t)WiFi.channel(i);
      a.rssi = (int8_t)WiFi.RSSI(i);
      a.auth = (uint8_t)WiFi.encryptionType(i);
    }
    qsort(aps, apCount, sizeof(WifiAp), byRssi);
    lastFullAt = millis();
    fullScans++;
    Serial.printf("wifi: %d networks\n", apCount);
  } else {
    targetRssi = 0;
    for (int i = 0; i < n; i++)
      if (memcmp(WiFi.BSSID(i), targetBssid, 6) == 0) targetRssi = (int8_t)WiFi.RSSI(i);
  }
  WiFi.scanDelete();
  return WifiScanState::Done;
}

int wifiApCount() { return apCount; }
const WifiAp &wifiAp(int i) { return aps[i]; }
uint32_t wifiScanAgeMs() { return fullScans ? millis() - lastFullAt : 0; }
uint32_t wifiScansDone() { return fullScans; }
int8_t wifiTargetRssi() { return targetRssi; }

const char *wifiAuthName(uint8_t auth) {
  switch ((wifi_auth_mode_t)auth) {
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Ent";
    case WIFI_AUTH_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    case WIFI_AUTH_WAPI_PSK: return "WAPI";
    case WIFI_AUTH_OWE: return "OWE";
    case WIFI_AUTH_WPA3_ENT_192: return "WPA3-Ent";
    default: return "Other";
  }
}

int wifiQuality(int rssi) {
  if (rssi >= -50) return 100;
  if (rssi <= -100) return 0;
  return 2 * (rssi + 100);
}

int wifiBars(int rssi) {
  if (rssi >= -55) return 4;
  if (rssi >= -67) return 3;
  if (rssi >= -78) return 2;
  if (rssi >= -88) return 1;
  return 0;
}

void wifiFormatBssid(const uint8_t b[6], char *out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", b[0], b[1], b[2], b[3], b[4], b[5]);
}

bool wifiSaveScan(char *msg, int n) {
  if (!storageInfo().mounted) {
    snprintf(msg, n, "!No SD card");
    return false;
  }
  if (!apCount) {
    snprintf(msg, n, "!Nothing to save yet");
    return false;
  }
  if (!SD.exists("/wifi/scans")) {
    SD.mkdir("/wifi");
    SD.mkdir("/wifi/scans");
  }
  char path[40];
  int idx = 1;
  for (; idx < 10000; idx++) {
    snprintf(path, sizeof path, "/wifi/scans/scan_%04d.csv", idx);
    if (!SD.exists(path)) break;
  }
  File f = SD.open(path, FILE_WRITE);
  if (!f) {
    snprintf(msg, n, "!Can't write to the card");
    return false;
  }
  f.print("ssid,bssid,channel,rssi_dbm,security\r\n");
  for (int i = 0; i < apCount; i++) {
    const WifiAp &a = aps[i];
    char mac[18];
    wifiFormatBssid(a.bssid, mac);
    // CSV-quote the SSID (it may contain commas or quotes).
    f.print('"');
    for (const char *c = a.ssid; *c; c++) {
      if (*c == '"') f.print('"');
      f.print(*c);
    }
    f.printf("\",%s,%u,%d,%s\r\n", mac, a.channel, a.rssi, wifiAuthName(a.auth));
  }
  f.close();
  snprintf(msg, n, "Saved scan_%04d.csv", idx);
  Serial.printf("wifi: saved %s (%d networks)\n", path, apCount);
  return true;
}
