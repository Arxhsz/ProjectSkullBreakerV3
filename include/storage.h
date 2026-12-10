// Project Skull Breaker v3 — microSD storage (Adafruit 4682 on the shared SPI bus).
//
// Mounting and the free-space count are slow (the FAT is scanned), so they
// run only in storageMount(); the UI reads the cached StorageInfo.
#pragma once
#include <stdint.h>

struct StorageInfo {
  bool mounted = false;
  char type[8] = "";         // "SDHC", "SDSC", "MMC"
  uint64_t total = 0;        // bytes, filesystem size
  uint64_t used = 0;         // bytes
  bool removed = false;      // was mounted, then the card disappeared
  uint8_t probe = 0xFF;      // raw CMD0 answer when mount failed
  char desc[32] = "not mounted"; // one-line summary, e.g. "SDHC 7.5 GB"
};

bool storageMount();                 // (re)mount; fills the cached info
const StorageInfo &storageInfo();
// Call often: every ~1.5 s it reads sector 0 to see if the card is still
// there. Returns true once when a mounted card has been pulled out (it is
// then unmounted; the user remounts from Settings > Storage).
bool storageCheckRemoved();
void formatBytes(uint64_t bytes, char *out, int n); // "6.9 GB", "512 KB"

struct DirEntry {
  char name[48];
  bool dir;
  uint32_t size;
};
// Lists `path` into out (folders first, then files, A-Z). Returns the number
// of entries, or -1 if the folder can't be opened.
int storageList(const char *path, DirEntry *out, int max);
