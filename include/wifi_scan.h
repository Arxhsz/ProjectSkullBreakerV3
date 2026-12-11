// Project Skull Breaker v3 — WiFi scanning engine (2.4 GHz, ESP32-S3).
//
// Passive/observational only: lists access points from normal scans and
// tracks one AP's signal. Nothing here transmits anything except the
// standard probe requests every WiFi scan sends.
//
// The radio is OFF unless a WiFi screen is open: screens call
// wifiRadioOn() on enter and wifiRadioOff() on exit.
#pragma once
#include <stdint.h>
#include "wifi_channels.h"

struct WifiAp {
  char ssid[33];     // "" for hidden networks
  uint8_t bssid[6];
  uint8_t channel;
  int8_t rssi;       // dBm
  uint8_t auth;      // wifi_auth_mode_t
};

constexpr int WIFI_MAX_APS = 80;

enum class WifiScanState : uint8_t { Idle, Running, Done, Failed };

void wifiRadioOn();
void wifiRadioOff();

// Full scan across the driver's configured channels. Async.
bool wifiScanStart();
WifiChannelRange wifiScanChannels();
// Quick scan of one channel for one BSSID (signal monitor). Async.
bool wifiScanTarget(const uint8_t bssid[6], uint8_t channel);
// Call every loop. On the tick a scan finishes it returns Done once
// (results copied), then Idle.
WifiScanState wifiScanPoll();
bool wifiScanning();

// Results of the last FULL scan, strongest first.
int wifiApCount();
const WifiAp &wifiAp(int i);
uint32_t wifiScanAgeMs();  // since the last full scan finished
uint32_t wifiScansDone();  // full scans completed since boot

// Result of the last TARGET scan: rssi, or 0 if the AP wasn't heard.
int8_t wifiTargetRssi();

const char *wifiAuthName(uint8_t auth); // "Open", "WPA2", "WPA2/WPA3", ...
int wifiQuality(int rssi);              // 0..100 %
int wifiBars(int rssi);                 // 0..4
void wifiFormatBssid(const uint8_t b[6], char *out); // "AA:BB:CC:DD:EE:FF"

// Saves the last full scan as CSV in /wifi/scans (scan_0001.csv, ...).
// msg gets a short result for a notification ('!' prefix = error).
bool wifiSaveScan(char *msg, int n);
