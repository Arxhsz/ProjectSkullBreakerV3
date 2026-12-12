#include "radio_snapshot.h"
#include "storage.h"
#include <Arduino.h>
#include <SD.h>
#include <string.h>
#include <stdlib.h>

namespace {
constexpr char MAGIC[] = "SB3-RADIO-1";
constexpr size_t MAX_RECORD = 512;

bool readNumber(const char *&cursor, int64_t &value, char separator, int64_t min, int64_t max) {
  if (*cursor != '-' && (*cursor < '0' || *cursor > '9')) return false;
  char *end;
  value = strtoll(cursor, &end, 10);
  if (end == cursor || *end != separator || value < min || value > max) return false;
  cursor = end + 1;
  return true;
}
}

bool isRadioSnapshot(const char *name) {
  const char *suffix = strrchr(name, '.');
  return suffix && !strcasecmp(suffix, ".sb3");
}

bool saveRadioSnapshot(const RadioSnapshot &s, char *message, size_t size) {
  if (!storageInfo().mounted) {
    snprintf(message, size, "!No SD card");
    return false;
  }

  const char *root = s.kind == RadioKind::Wifi ? "/wifi" : "/bluetooth";
  char folder[28], path[56], temporary[60], body[MAX_RECORD];
  snprintf(folder, sizeof folder, "%s/scans", root);
  if (!SD.exists(root)) SD.mkdir(root);
  if (!SD.exists(folder) && !SD.mkdir(folder)) {
    snprintf(message, size, "!Can't open scans folder");
    return false;
  }

  unsigned index = 1;
  for (; index <= 9999; ++index) {
    snprintf(path, sizeof path, "%s/snapshot_%04u.sb3", folder, index);
    snprintf(temporary, sizeof temporary, "%s/.snapshot_%04u.tmp", folder, index);
    if (!SD.exists(path) && !SD.exists(temporary)) break;
    if (!(index % 32)) yield();
  }
  if (index > 9999) {
    snprintf(message, size, "!Snapshot folder full");
    return false;
  }

  int used = snprintf(body, sizeof body, "%s\n%u %lu %lu %lu %d\n", MAGIC,
      static_cast<unsigned>(s.kind), (unsigned long)s.devices,
      (unsigned long)s.reports, (unsigned long)s.connectable, s.strongestDbm);
  if (s.kind == RadioKind::Wifi) {
    for (int ch = 1; ch <= WIFI_MAX_CHANNEL; ++ch) {
      const auto &sample = s.channels[ch];
      const int written = snprintf(body + used, sizeof body - used, "%lu %lu\n",
          (unsigned long)sample.frames, (unsigned long)sample.listenMs);
      if (written < 0 || written >= static_cast<int>(sizeof body) - used) {
        snprintf(message, size, "!Snapshot too large");
        return false;
      }
      used += written;
    }
  }

  File f = SD.open(temporary, FILE_WRITE);
  if (!f) {
    snprintf(message, size, "!Can't write snapshot");
    return false;
  }
  const bool complete = f.write(reinterpret_cast<const uint8_t *>(body), used) == static_cast<size_t>(used);
  f.close();
  if (!complete || !SD.rename(temporary, path)) {
    SD.remove(temporary);
    snprintf(message, size, "!Can't save snapshot");
    return false;
  }
  snprintf(message, size, "Saved snapshot_%04u.sb3", index);
  return true;
}

bool readRadioSnapshot(const char *folder, const char *name, RadioSnapshot &snapshot) {
  if (!storageInfo().mounted || !isRadioSnapshot(name)) return false;
  String path(folder);
  if (!path.endsWith("/")) path += '/';
  path += name;
  File f = SD.open(path.c_str());
  if (!f || f.isDirectory() || f.size() >= MAX_RECORD) return false;
  char body[MAX_RECORD];
  const size_t expected = f.size();
  const size_t length = f.read(reinterpret_cast<uint8_t *>(body), expected);
  if (length != expected) return false;
  body[length] = 0;

  const size_t prefix = sizeof MAGIC - 1;
  if (strncmp(body, MAGIC, prefix) || body[prefix] != '\n') return false;
  int64_t kind, devices, reports, connectable, strongest;
  const char *cursor = body + prefix + 1;
  if (!readNumber(cursor, kind, ' ', 1, 2) ||
      !readNumber(cursor, devices, ' ', 0, UINT32_MAX) ||
      !readNumber(cursor, reports, ' ', 0, UINT32_MAX) ||
      !readNumber(cursor, connectable, ' ', 0, devices) ||
      !readNumber(cursor, strongest, '\n', -127, 0)) return false;

  RadioSnapshot result{};
  result.kind = static_cast<RadioKind>(kind);
  result.devices = devices;
  result.reports = reports;
  result.connectable = connectable;
  result.strongestDbm = strongest;
  if (result.kind == RadioKind::Wifi) {
    for (int ch = 1; ch <= WIFI_MAX_CHANNEL; ++ch) {
      int64_t frames, dwell;
      if (!readNumber(cursor, frames, ' ', 0, UINT32_MAX) ||
          !readNumber(cursor, dwell, '\n', 0, 60000) || (!dwell && frames)) return false;
      result.channels[ch] = {static_cast<uint32_t>(frames), static_cast<uint32_t>(dwell)};
    }
  }
  if (*cursor) return false;
  snapshot = result;
  return true;
}

uint32_t snapshotRate(const SnapshotChannel &sample) {
  return sample.listenMs ? min<uint64_t>(UINT32_MAX,
      (static_cast<uint64_t>(sample.frames) * 1000 + sample.listenMs / 2) / sample.listenMs) : 0;
}
