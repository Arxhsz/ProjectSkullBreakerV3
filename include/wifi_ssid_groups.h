#pragma once

#include <stdint.h>
#include <stdio.h>
#include <string.h>

struct SsidGroup {
  int rep;         // index of the strongest access point in the group
  uint16_t channels;
  int count;
};

// Preserve the input order of first sightings and keep unnamed APs separate.
template <typename Ap, size_t Capacity>
int groupWifiSsids(const Ap &(*apAt)(int), int count, SsidGroup (&groups)[Capacity]) {
  int groupCount = 0;
  for (int i = 0; i < count && i < static_cast<int>(Capacity); ++i) {
    const Ap &ap = apAt(i);
    int group = 0;
    if (ap.ssid[0]) {
      while (group < groupCount && strcmp(apAt(groups[group].rep).ssid, ap.ssid) != 0) {
        ++group;
      }
    } else {
      group = groupCount;
    }
    if (group == groupCount) {
      groups[groupCount++] = {i, 0, 0};
    }
    SsidGroup &entry = groups[group];
    ++entry.count;
    if (ap.channel >= 1 && ap.channel <= 14) {
      entry.channels |= 1u << ap.channel;
    }
    if (ap.rssi > apAt(entry.rep).rssi) {
      entry.rep = i;
    }
  }
  return groupCount;
}

// Compact ranges leave more room for the SSID on the display ("1,6-8,11").
inline void formatWifiChannels(uint16_t mask, char (&out)[24]) {
  size_t used = 0;
  for (int channel = 1; channel <= 14; ++channel) {
    if (!(mask & (1u << channel))) continue;
    int last = channel;
    while (last < 14 && (mask & (1u << (last + 1)))) ++last;
    const char *separator = used ? "," : "";
    const int written = channel == last
        ? snprintf(out + used, sizeof out - used, "%s%d", separator, channel)
        : snprintf(out + used, sizeof out - used, "%s%d-%d", separator, channel, last);
    if (written < 0 || static_cast<size_t>(written) >= sizeof out - used) return;
    used += written;
    channel = last;
  }
  if (!used) strcpy(out, "?");
}
