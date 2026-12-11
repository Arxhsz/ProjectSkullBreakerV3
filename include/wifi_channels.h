#pragma once

constexpr int WIFI_MAX_CHANNEL = 14;

struct WifiChannelRange {
  int first;
  int last;

  bool contains(int channel) const { return channel >= first && channel <= last; }
  int next(int channel) const { return channel < last && channel >= first ? channel + 1 : first; }
};

// The ESP32-S3 driver country configuration, read with its radio enabled.
WifiChannelRange wifiDriverChannels();
