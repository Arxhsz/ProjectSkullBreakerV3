// Project Skull Breaker v3 — microSD storage. See include/storage.h.
//
// Wiring by the breakout's own labels (Adafruit 4682):
//   3V->3.3V, GND->GND, CLK->GPIO12, SI(CMD)->GPIO11, SO(D0)->GPIO13,
//   CS(D3)->GPIO9. Leave D1, DAT2, DET unconnected.

#include "storage.h"
#include <Arduino.h>
#include <SD.h>
#include <SPI.h>
#include <string.h>
#include "ff.h"
#include "pins.h"
#include "sd_diskio.h"

static constexpr uint32_t POLL_MS = 1500;
static constexpr uint32_t MOUNT_RETRY_MS = 30000;
static StorageInfo info;
static uint32_t lastPoll, lastMount;
static bool mountFailedWithCard;

const StorageInfo &storageInfo() { return info; }

void formatBytes(uint64_t b, char *out, int n) {
  const char *units[] = {"B", "KB", "MB", "GB", "TB"};
  double v = (double)b;
  int u = 0;
  while (v >= 1024.0 && u < 4) {
    v /= 1024.0;
    u++;
  }
  if (u == 0) snprintf(out, n, "%u B", (unsigned)b);
  else snprintf(out, n, v < 10 ? "%.1f %s" : "%.0f %s", v, units[u]);
}

// Raw CMD0 probe: 0x01 = card answers (so it's a format issue), 0xFF = no
// answer (wiring / no card). Run only when no filesystem is mounted.
static uint8_t probeSdRaw() {
  pinMode(PIN_SD_CS, OUTPUT);
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.beginTransaction(SPISettings(400000, MSBFIRST, SPI_MODE0));
  for (int i = 0; i < 10; i++) SPI.transfer(0xFF); // 80 clocks, CS high
  digitalWrite(PIN_SD_CS, LOW);
  const uint8_t cmd0[] = {0x40, 0, 0, 0, 0, 0x95};
  for (uint8_t b : cmd0) SPI.transfer(b);
  uint8_t r1 = 0xFF;
  for (int i = 0; i < 10 && r1 == 0xFF; i++) r1 = SPI.transfer(0xFF);
  digitalWrite(PIN_SD_CS, HIGH);
  SPI.transfer(0xFF);
  SPI.endTransaction();
  return r1;
}

bool storageMount() {
  SD.end();
  info = StorageInfo();
  // Fast first; slow clocks rescue long wires / breadboards.
  const uint32_t clocks[] = {20000000, 4000000, 1000000};
  for (uint32_t hz : clocks) {
    if (SD.begin(PIN_SD_CS, SPI, hz)) {
      info.mounted = true;
      break;
    }
  }
  lastMount = lastPoll = millis();
  mountFailedWithCard = false;
  if (!info.mounted) {
    info.probe = probeSdRaw();
    mountFailedWithCard = info.probe == 0x01;
    snprintf(info.desc, sizeof info.desc, info.probe == 0x01 ? "card not FAT32" : "no card / wiring");
    Serial.printf("SD: mount failed, raw probe 0x%02X\n", info.probe);
    return false;
  }
  const char *type = "SD";
  switch (SD.cardType()) {
    case CARD_MMC: type = "MMC"; break;
    case CARD_SD: type = "SDSC"; break;
    case CARD_SDHC: type = "SDHC"; break;
    default: break;
  }
  snprintf(info.type, sizeof info.type, "%s", type);
  const uint32_t t0 = millis();
  info.total = SD.totalBytes();
  info.used = SD.usedBytes(); // scans the FAT: slow, so cached here
  char size[16];
  formatBytes(SD.cardSize(), size, sizeof size);
  snprintf(info.desc, sizeof info.desc, "%s %s", type, size);
  Serial.printf("SD: mounted, %s, used %llu of %llu (%lu ms)\n", info.desc, info.used,
                info.total, (unsigned long)(millis() - t0));
  return true;
}

bool storagePoll() {
  const uint32_t now = millis();
  if (now - lastPoll < POLL_MS) return false;
  lastPoll = now;
  if (!info.mounted) {
    if (probeSdRaw() != 0x01) {
      mountFailedWithCard = false;
      return false;
    }
    if (mountFailedWithCard && now - lastMount < MOUNT_RETRY_MS) return false;
    const bool wasRemoved = info.removed;
    if (storageMount()) return true;
    info.removed = wasRemoved;
    mountFailedWithCard = true;
    return false;
  }

  static uint8_t sector[512];
  if (SD.readRAW(sector, 0)) return false;
  SD.end();
  info = StorageInfo();
  info.removed = true;
  snprintf(info.desc, sizeof info.desc, "card removed");
  Serial.println("SD: card removed");
  return true;
}

static int compareEntries(const void *a, const void *b) {
  const DirEntry *x = (const DirEntry *)a, *y = (const DirEntry *)b;
  if (x->dir != y->dir) return x->dir ? -1 : 1;
  return strcasecmp(x->name, y->name);
}

int storageList(const char *path, DirEntry *out, int max) {
  if (!info.mounted) return -1;
  File dir = SD.open(path);
  if (!dir || !dir.isDirectory()) return -1;
  int n = 0;
  for (File f = dir.openNextFile(); f && n < max; f = dir.openNextFile()) {
    const char *name = f.name();
    const char *slash = strrchr(name, '/');
    if (slash) name = slash + 1;
    if (name[0] == '.' || strcmp(name, "System Volume Information") == 0) {
      f.close();
      continue;
    }
    snprintf(out[n].name, sizeof out[n].name, "%s", name);
    out[n].dir = f.isDirectory();
    out[n].size = out[n].dir ? 0 : (uint32_t)f.size();
    f.close();
    n++;
  }
  dir.close();
  qsort(out, n, sizeof(DirEntry), compareEntries);
  return n;
}

// ------------------------------------------------------------ folder tree
// One top folder per radio / feature area; results go in its subfolders.
const char *const STORAGE_FOLDERS[] = {
    "/wifi",      "/wifi/scans",      "/wifi/captures", "/wifi/lists",
    "/bluetooth", "/bluetooth/scans", "/bluetooth/captures",
    "/nrf24",     "/nrf24/scans",     "/nrf24/captures",
    "/tools",     "/logs",
    "/system",    "/system/config",   "/system/themes",
};
const int STORAGE_FOLDER_COUNT = sizeof(STORAGE_FOLDERS) / sizeof(STORAGE_FOLDERS[0]);

static const char README[] =
    "Project Skull Breaker v3 - SD card layout\r\n"
    "\r\n"
    "wifi/       WiFi scans, captures and lists (SSIDs etc.)\r\n"
    "bluetooth/  BLE scans and captures\r\n"
    "nrf24/      2.4 GHz (NRF24) scans and captures\r\n"
    "tools/      Tool data\r\n"
    "logs/       Device logs\r\n"
    "system/     Config backups and themes\r\n"
    "\r\n"
    "Created by Settings > Storage. Safe to recreate: existing files are kept.\r\n";

int storageSetupFolders() {
  if (!info.mounted) return -1;
  int made = 0;
  for (int i = 0; i < STORAGE_FOLDER_COUNT; i++) {
    if (SD.exists(STORAGE_FOLDERS[i])) continue;
    if (SD.mkdir(STORAGE_FOLDERS[i])) made++;
    else Serial.printf("SD: mkdir %s failed\n", STORAGE_FOLDERS[i]);
  }
  File f = SD.open("/README.txt", FILE_WRITE); // FILE_WRITE truncates: always current
  if (f) {
    f.write((const uint8_t *)README, sizeof README - 1);
    f.close();
  }
  info.used = SD.usedBytes();
  Serial.printf("SD: folders ready (%d created)\n", made);
  return made;
}

// ----------------------------------------------------------------- format
bool storageFormat(char *msg, int n) {
  SD.end();
  info = StorageInfo();
  const uint8_t pdrv = sdcard_init(PIN_SD_CS, &SPI, 20000000);
  if (pdrv == 0xFF) {
    snprintf(msg, n, "!Format failed: no card");
    storageMount();
    return false;
  }
  const char drv[3] = {(char)('0' + pdrv), ':', 0};
  const UINT WORK = 16 * 1024;
  void *work = malloc(WORK);
  FRESULT r = FR_NOT_ENOUGH_CORE;
  const uint32_t t0 = millis();
  if (work) {
    // FAT32 with 32 KB clusters (what PCs use for SDHC); cards too small
    // for that get whatever FAT type fits.
    const MKFS_PARM fat32 = {FM_FAT32, 2, 0, 0, 32768};
    r = f_mkfs(drv, &fat32, work, WORK);
    if (r == FR_MKFS_ABORTED) {
      const MKFS_PARM any = {FM_ANY, 2, 0, 0, 0};
      r = f_mkfs(drv, &any, work, WORK);
    }
    free(work);
  }
  sdcard_uninit(pdrv);
  Serial.printf("SD: f_mkfs -> %d (%lu ms)\n", (int)r, (unsigned long)(millis() - t0));
  if (r != FR_OK) {
    snprintf(msg, n, "!Format failed (error %d)", (int)r);
    storageMount();
    return false;
  }
  if (!storageMount()) {
    snprintf(msg, n, "!Formatted, but mount failed");
    return false;
  }
  storageSetupFolders();
  snprintf(msg, n, "Formatted %s, folders ready", info.desc);
  return true;
}
