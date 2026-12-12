#pragma once
#include "wifi_channels.h"
#include <stddef.h>
#include <stdint.h>

enum class RadioKind : uint8_t { Wifi = 1, Ble = 2 };

struct SnapshotChannel {
  uint32_t frames, listenMs;
};
struct RadioSnapshot {
  RadioKind kind;
  uint32_t devices, reports, connectable;
  int strongestDbm; // zero means unavailable
  SnapshotChannel channels[WIFI_MAX_CHANNEL + 1];
};

bool isRadioSnapshot(const char *name);
bool saveRadioSnapshot(const RadioSnapshot &snapshot, char *message, size_t size);
bool readRadioSnapshot(const char *folder, const char *name, RadioSnapshot &snapshot);
uint32_t snapshotRate(const SnapshotChannel &sample);
