#pragma once
#include <stdint.h>
#include "wifi_waterfall.h"

constexpr int BLE_DEVICE_LIMIT = 64;
constexpr int BLE_RATE_SAMPLES = 64;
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
  uint8_t serviceWidth;
  uint32_t reports;
  uint32_t lastSeen;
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
int bleAdvertiserCount();
const BleAdvertiser &bleAdvertiserAt(int index);
const BleAdvertiser *bleFindAdvertiser(const uint8_t address[6], uint8_t type);
bool bleAdvertiserIsRandom(const BleAdvertiser &device);
