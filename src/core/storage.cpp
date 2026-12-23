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
    Serial.printf("SD: mount failed, raw probe 0x%02X\r\n", info.probe);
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
  Serial.printf("SD: mounted, %s, used %llu of %llu (%lu ms)\r\n", info.desc, info.used,
                info.total, (unsigned long)(millis() - t0));
  return true;
}

uint32_t storagePollDelayMs() {
  const uint32_t elapsed = millis() - lastPoll;
  return elapsed < POLL_MS ? POLL_MS - elapsed : 0;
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

int storageList(const char *path, DirEntry *out, int max, bool *more, int skip) {
  if (more) *more = false;
  if (!info.mounted) return -1;
  File dir = SD.open(path);
  if (!dir || !dir.isDirectory()) return -1;
  int n = 0;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char *name = f.name();
    const char *slash = strrchr(name, '/');
    if (slash) name = slash + 1;
    if (name[0] == '.' || strcmp(name, "System Volume Information") == 0) {
      f.close();
      continue;
    }
    if (strlen(name) >= sizeof out[n].name) continue;
    if (skip > 0) { --skip; continue; }
    if (n == max) {
      if (more) *more = true;
      break;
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

namespace {
String childPath(const char *folder, const char *name) {
  String path(folder);
  if (!path.endsWith("/")) path += '/';
  path += name;
  return path;
}

bool validName(const char *name) {
  size_t length = 0, units = 0;
  for (; name[length]; ++length) {
    const unsigned char c = name[length];
    if (c < 32 || strchr("\"*/:<>?\\|", c)) return false;
    if ((c & 0xC0) != 0x80) units += c >= 0xF0 ? 2 : 1;
  }
  return length && units <= 255 && name[length - 1] != '.' && name[length - 1] != ' ';
}

// Return a complete UTF-8 prefix within a FAT UTF-16 length budget.
size_t namePrefix(const char *name, size_t limit, size_t maxUnits) {
  size_t bytes = 0;
  while (bytes < limit && name[bytes] && maxUnits) {
    const size_t start = bytes++;
    const size_t units = static_cast<unsigned char>(name[start]) >= 0xF0 ? 2 : 1;
    if (units > maxUnits) return start;
    maxUnits -= units;
    while (bytes < limit && (static_cast<unsigned char>(name[bytes]) & 0xC0) == 0x80) ++bytes;
  }
  return bytes;
}

String availablePath(const char *folder, const char *name) {
  const char *end = name + strlen(name);
  const char *ext = strrchr(name, '.');
  if (!ext || ext == name) ext = end;
  size_t extUnits = 0;
  for (const char *p = ext; *p; ++p) {
    const unsigned char c = *p;
    if ((c & 0xC0) != 0x80) extUnits += c >= 0xF0 ? 2 : 1;
  }
  if (extUnits > 247) { ext = end; extUnits = 0; }
  for (int i = 1; i <= 999; ++i) {
    char suffix[8];
    snprintf(suffix, sizeof suffix, " (%d)", i);
    const size_t stem = namePrefix(name, ext - name, 255 - extUnits - strlen(suffix));
    String candidate = String(name).substring(0, stem);
    candidate += suffix;
    candidate += ext;
    if (!validName(candidate.c_str())) return {};
    const String path = childPath(folder, candidate.c_str());
    if (!SD.exists(path.c_str())) return path;
  }
  return {};
}

bool removeTree(const String &path, int depth) {
  if (!depth) return false;
  File entry = SD.open(path.c_str());
  if (!entry) return false;
  if (!entry.isDirectory()) {
    entry.close();
    return SD.remove(path.c_str());
  }

  for (;;) {
    File child = entry.openNextFile();
    if (!child) break;
    const String childName(child.name());
    const String childPathName = childPath(path.c_str(), childName.c_str());
    child.close();
    entry.close();
    if (!removeTree(childPathName, depth - 1)) return false;
    yield();
    // Reopen after changing entries so the iterator cannot skip children.
    entry = SD.open(path.c_str());
    if (!entry) return false;
  }
  entry.close();
  return SD.rmdir(path.c_str());
}
}

RenameResult storageRename(const char *folder, const char *oldName, const char *newName,
                           RenameMode mode) {
  if (!info.mounted) return RenameResult::Failed;
  if (!validName(newName)) return RenameResult::Invalid;
  if (!strcmp(oldName, newName)) return RenameResult::Ok;
  const String source = childPath(folder, oldName);
  const String target = childPath(folder, newName);
  if (!SD.exists(source.c_str())) return RenameResult::Failed;
  const bool caseOnly = !strcasecmp(oldName, newName);
  if (!caseOnly && !SD.exists(target.c_str()))
    return SD.rename(source.c_str(), target.c_str()) ? RenameResult::Ok : RenameResult::Failed;

  if (!caseOnly && mode == RenameMode::Check) return RenameResult::Exists;
  if (!caseOnly && mode == RenameMode::KeepBoth) {
    const String unique = availablePath(folder, newName);
    return unique.length() && SD.rename(source.c_str(), unique.c_str()) ?
        RenameResult::Ok : RenameResult::Failed;
  }
  if (!caseOnly) {
    File original = SD.open(source.c_str());
    File existing = SD.open(target.c_str());
    if (!original || !existing || original.isDirectory() || existing.isDirectory())
      return RenameResult::Failed;
  }
  const String backup = availablePath(folder, "SB3 rename backup");
  const String displaced = caseOnly ? source : target;
  if (!backup.length() || !SD.rename(displaced.c_str(), backup.c_str())) return RenameResult::Failed;
  const String moving = caseOnly ? backup : source;
  if (!SD.rename(moving.c_str(), target.c_str()))
    return SD.rename(backup.c_str(), displaced.c_str()) ? RenameResult::Failed : RenameResult::BackupKept;
  if (!caseOnly && !SD.remove(backup.c_str())) return RenameResult::BackupKept;
  return RenameResult::Ok;
}

bool storageDelete(const char *folder, const char *name) {
  if (!info.mounted || !name[0] || !strcmp(name, ".") || !strcmp(name, "..") || strchr(name, '/'))
    return false;
  return removeTree(childPath(folder, name), 24);
}

// ------------------------------------------------------------ folder tree
// One top folder per radio / feature area; results go in its subfolders.
const char *const STORAGE_FOLDERS[] = {
    "/wifi",      "/wifi/scans",      "/wifi/captures", "/wifi/lists",
    "/wifi/html",
    "/bluetooth", "/bluetooth/scans", "/bluetooth/captures",
    "/nrf24",     "/nrf24/scans",     "/nrf24/captures",
    "/tools",     "/logs",
    "/system",    "/system/config",   "/system/themes",
    "/usb",       "/usb/ducky",
    "/usb/ducky/windows", "/usb/ducky/macos", "/usb/ducky/linux",
};
const int STORAGE_FOLDER_COUNT = sizeof(STORAGE_FOLDERS) / sizeof(STORAGE_FOLDERS[0]);

static const char README[] =
    "Project Skull Breaker v3 - SD card layout\r\n"
    "\r\n"
    "wifi/       WiFi scans, captures and lists (SSIDs etc.)\r\n"
    "wifi/html/  Evil Portal pages (see README.txt there for the custom HTML guide)\r\n"
    "bluetooth/  BLE scans and captures\r\n"
    "nrf24/      2.4 GHz (NRF24) scans and captures\r\n"
    "tools/      Tool data\r\n"
    "logs/       Device logs\r\n"
    "system/     Config backups and themes\r\n"
    "\r\n"
    "Created by Settings > Storage. Safe to recreate: existing files are kept.\r\n";

// DuckyScript starter payloads (one per OS). Written only when missing, so a
// user's own edits are never overwritten.
static void writeTemplate(const char *path, const char *body) {
  if (SD.exists(path)) return;
  File f = SD.open(path, FILE_WRITE);
  if (!f) return;
  f.write((const uint8_t *)body, strlen(body));
  f.close();
}

static void writeDuckyTemplates() {
  writeTemplate("/usb/ducky/windows/hello.txt",
                "DELAY 800\r\nSTRING Hello from Skull Breaker\r\nENTER\r\n");
  writeTemplate("/usb/ducky/windows/notepad.txt",
                "GUI r\r\nDELAY 600\r\nSTRING notepad\r\nENTER\r\nDELAY 800\r\n"
                "STRING Ducky payload ran.\r\n");
  writeTemplate("/usb/ducky/macos/hello.txt",
                "DELAY 800\r\nSTRING Hello from Skull Breaker\r\nENTER\r\n");
  writeTemplate("/usb/ducky/macos/spotlight.txt",
                "GUI SPACE\r\nDELAY 600\r\nSTRING Notes\r\nENTER\r\nDELAY 900\r\n"
                "STRING Ducky payload ran.\r\n");
  writeTemplate("/usb/ducky/linux/hello.txt",
                "DELAY 800\r\nSTRING Hello from Skull Breaker\r\nENTER\r\n");
  writeTemplate("/usb/ducky/linux/terminal.txt",
                "CTRL ALT t\r\nDELAY 900\r\nSTRING uname -a\r\nENTER\r\n");
}

// Evil Portal sample pages and the custom-HTML guide. Written only when
// missing, so a user's own edits are never overwritten.
static const char PORTAL_GUIDE[] =
    "Project Skull Breaker v3 - Evil Portal custom HTML guide\r\n"
    "=========================================================\r\n"
    "\r\n"
    "Put your own .html pages in this folder: /wifi/html\r\n"
    "Then open WiFi > Attacks > Evil Portal, set Page to \"Custom SD\" and pick\r\n"
    "a file on the \"HTML file\" row.\r\n"
    "\r\n"
    "What gets captured\r\n"
    "------------------\r\n"
    "Form fields named email, username or user become the captured \"user\".\r\n"
    "Fields named password or pass become the captured \"password\".\r\n"
    "Captures show on the run screen and are appended to /wifi/portal/creds.csv\r\n"
    "\r\n"
    "Pages\r\n"
    "-----\r\n"
    "* Any file in this folder is served by name:\r\n"
    "    GET  /myfile.html   ->  /wifi/html/myfile.html\r\n"
    "    POST /myfile.html   ->  same file (after its fields are captured)\r\n"
    "  A request for \"/\" (or a captive-portal probe) serves the file you picked.\r\n"
    "* Single page (example-single.html): the form posts to action=\"/\" and the\r\n"
    "  portal answers with a \"You're connected\" page after capturing it.\r\n"
    "* Two page (example-2page-1.html + example-2page-2.html):\r\n"
    "    page 1 posts name=\"email\" to action=\"/example-2page-2.html\"\r\n"
    "    page 2 is served next and shows the email that was typed wherever\r\n"
    "    {{email}} appears in the HTML. Its form posts name=\"password\" to \"/\".\r\n"
    "  {{email}} is replaced in every custom page, single or two page.\r\n"
    "\r\n"
    "Tips\r\n"
    "----\r\n"
    "* Keep each file under about 4000 characters.\r\n"
    "* There is no internet behind the portal: use inline CSS, inline SVG or\r\n"
    "  data: URIs for images; external fonts/scripts will not load.\r\n"
    "* Pages are read when they are requested, but the attack reads the picked\r\n"
    "  file when it starts - re-open the attack after editing a page.\r\n"
    "* Every .html file in this folder appears in the HTML file picker.\r\n";

static const char PORTAL_EXAMPLE_SINGLE[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Sign in</title>
<style>
  body { margin: 0; font-family: -apple-system, Arial, sans-serif; background: #f2f4f7; color: #222; }
  .card { max-width: 380px; margin: 12vh auto; background: #fff; padding: 28px; border-radius: 12px;
          box-shadow: 0 4px 18px rgba(0,0,0,.12); }
  h1 { margin: 0 0 6px; font-size: 22px; }
  p  { margin: 0 0 20px; font-size: 14px; color: #666; }
  input { width: 100%; box-sizing: border-box; padding: 12px; margin: 0 0 12px; font-size: 16px;
          border: 1px solid #c8cdd3; border-radius: 6px; }
  button { width: 100%; padding: 12px; font-size: 16px; border: 0; border-radius: 6px;
           background: #2f6fed; color: #fff; }
</style>
</head>
<body>
  <div class="card">
    <h1>Welcome</h1>
    <p>Sign in to continue.</p>
    <form method="post" action="/">
      <input name="email" type="email" placeholder="Email" autocomplete="username" required>
      <input name="password" type="password" placeholder="Password" autocomplete="current-password" required>
      <button type="submit">Connect</button>
    </form>
  </div>
</body>
</html>
)HTML";

static const char PORTAL_EXAMPLE_TWO_A[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Sign in</title>
<style>
  body { margin: 0; font-family: -apple-system, Arial, sans-serif; background: #fff; color: #222; }
  .card { max-width: 380px; margin: 16vh auto; padding: 0 24px; }
  h1 { margin: 0 0 8px; font-size: 24px; font-weight: 500; }
  p { margin: 0 0 24px; color: #555; font-size: 14px; }
  input { width: 100%; box-sizing: border-box; padding: 13px; font-size: 16px;
          border: 1px solid #c8cdd3; border-radius: 6px; }
  button { width: 100%; margin-top: 18px; padding: 12px; font-size: 16px; border: 0;
           border-radius: 6px; background: #2f6fed; color: #fff; }
</style>
</head>
<body>
  <div class="card">
    <h1>Sign in</h1>
    <p>Enter your account email to continue.</p>
    <form method="post" action="/example-2page-2.html">
      <input name="email" type="email" placeholder="Email" autocomplete="username" autofocus required>
      <button type="submit">Next</button>
    </form>
  </div>
</body>
</html>
)HTML";

static const char PORTAL_EXAMPLE_TWO_B[] = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Enter your password</title>
<style>
  body { margin: 0; font-family: -apple-system, Arial, sans-serif; background: #fff; color: #222; }
  .card { max-width: 380px; margin: 16vh auto; padding: 0 24px; }
  h1 { margin: 0 0 8px; font-size: 24px; font-weight: 500; }
  .who { display: inline-block; margin: 0 0 22px; padding: 5px 14px; border: 1px solid #c8cdd3;
         border-radius: 20px; font-size: 14px; color: #444; }
  input[type=password] { width: 100%; box-sizing: border-box; padding: 13px; font-size: 16px;
          border: 1px solid #c8cdd3; border-radius: 6px; }
  button { width: 100%; margin-top: 18px; padding: 12px; font-size: 16px; border: 0;
           border-radius: 6px; background: #2f6fed; color: #fff; }
</style>
</head>
<body>
  <div class="card">
    <h1>Enter your password</h1>
    <div class="who">{{email}}</div>
    <form method="post" action="/">
      <input name="password" type="password" placeholder="Password" autocomplete="current-password" autofocus required>
      <button type="submit">Sign in</button>
    </form>
  </div>
</body>
</html>
)HTML";

static void writePortalTemplates() {
  writeTemplate("/wifi/html/README.txt", PORTAL_GUIDE);
  writeTemplate("/wifi/html/example-single.html", PORTAL_EXAMPLE_SINGLE);
  writeTemplate("/wifi/html/example-2page-1.html", PORTAL_EXAMPLE_TWO_A);
  writeTemplate("/wifi/html/example-2page-2.html", PORTAL_EXAMPLE_TWO_B);
}

int storageSetupFolders() {
  if (!info.mounted) return -1;
  int made = 0;
  for (int i = 0; i < STORAGE_FOLDER_COUNT; i++) {
    if (SD.exists(STORAGE_FOLDERS[i])) continue;
    if (SD.mkdir(STORAGE_FOLDERS[i])) made++;
    else Serial.printf("SD: mkdir %s failed\r\n", STORAGE_FOLDERS[i]);
  }
  File f = SD.open("/README.txt", FILE_WRITE); // FILE_WRITE truncates: always current
  if (f) {
    f.write((const uint8_t *)README, sizeof README - 1);
    f.close();
  }
  writeDuckyTemplates();
  writePortalTemplates();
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
