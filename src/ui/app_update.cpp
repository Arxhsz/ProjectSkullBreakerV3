// Project Skull Breaker v3 — SD-card firmware updater.
//
// Reads /system/firmware.bin from the microSD card and writes it to the
// inactive OTA app slot with the esp32 Update library, then sets that slot
// as the boot partition and reboots. Requires the two-slot OTA partition
// table (partitions.csv: ota_0 + ota_1); on the single-factory layout there
// is no second slot and Update.begin() fails cleanly with a message.
//
// To use: copy a firmware.bin built for this board to /system/firmware.bin on
// the card, then run Settings > System > Update from SD. The running firmware
// is untouched until the new image is fully written and verified, so a bad or
// interrupted write just fails on-screen rather than bricking the device.

#include <Arduino.h>
#include <SD.h>
#include <Update.h>
#include "apps.h"
#include "ui.h"
#include "ui_kit.h"
#include "storage.h"
#include "render.h"

namespace {
namespace ota {

enum State { CHECK, READY, FLASHING, DONE, FAILED };
State state;
char info[64];
size_t fileSize;
int pct;

const char *FW_PATH = "/system/firmware.bin";
// A real app image starts with the ESP32 image magic byte; anything smaller
// than one flash sector is certainly not firmware.
constexpr size_t MIN_IMAGE = 0x10000; // 64 KB

void scan() {
  state = CHECK;
  pct = 0;
  info[0] = 0;
  if (!storageInfo().mounted) { snprintf(info, sizeof info, "Insert an SD card"); return; }
  File f = SD.open(FW_PATH);
  if (!f) { snprintf(info, sizeof info, "No %s", FW_PATH); return; }
  fileSize = f.size();
  uint8_t magic = 0;
  f.read(&magic, 1);
  f.close();
  if (fileSize < MIN_IMAGE) { snprintf(info, sizeof info, "File too small to be firmware"); return; }
  if (magic != 0xE9) { snprintf(info, sizeof info, "Not a valid firmware image"); return; }
  char sz[16];
  formatBytes(fileSize, sz, sizeof sz);
  snprintf(info, sizeof info, "%s  found on SD", sz);
  state = READY;
}

void enter() { scan(); }

void drawBar() {
  const kit::Pal &p = kit::pal();
  const int cx = rd::W / 2;
  const int x = 30, w = rd::W - 60, h = 22;
  const int y = kit::contentTop() + 80;
  rd::fillRoundRect(x, y, w, h, 11, p.surf);
  int fw = (int)((long)w * pct / 100);
  if (fw > 0) {
    if (fw < 4) fw = 4;
    rd::fillRoundRect(x, y, fw, h, fw < 22 ? fw / 2 : 11, kit::accent());
  }
  char t[8];
  snprintf(t, sizeof t, "%d%%", pct);
  rd::textCentered(kit::fBig(), cx, y + h + 18, t, p.text);
}

void draw() {
  const kit::Pal &p = kit::pal();
  (void)p;
  switch (state) {
    case CHECK:
      kit::header("Update from SD", FW_PATH);
      kit::message(ICON_SD_X, "Not ready", info, kit::ink());
      kit::footer(nullptr, "rescan", true);
      break;
    case READY:
      kit::header("Update from SD", FW_PATH);
      kit::message(ICON_RESTORE, "Firmware ready", info, kit::ink());
      kit::footer(nullptr, "flash", true);
      break;
    case FLASHING:
      kit::header("Updating firmware", "Do not power off");
      drawBar();
      kit::footer(nullptr, nullptr, false);
      break;
    case DONE:
      kit::header("Update complete", "Rebooting");
      kit::message(ICON_RESTORE, "Updated", "Restarting into new firmware", kit::ink());
      kit::footer(nullptr, nullptr, false);
      break;
    case FAILED:
      kit::header("Update from SD", FW_PATH);
      kit::message(ICON_SD_X, "Update failed", info, rd::hex(0xE05555));
      kit::footer(nullptr, "back", true);
      break;
  }
}

void onProgress(size_t done, size_t total) {
  int p = total ? (int)((uint64_t)done * 100 / total) : 0;
  if (p != pct) {
    pct = p;
    draw();
    rd::flush();
  }
}

void fail(const char *why) {
  snprintf(info, sizeof info, "%s", why && *why ? why : "unknown error");
  Update.abort();
  state = FAILED;
  draw();
  rd::flush();
}

void doFlash() {
  state = FLASHING;
  pct = 0;
  draw();
  rd::flush();

  File f = SD.open(FW_PATH);
  if (!f) { fail("Cannot open firmware file"); return; }
  if (!Update.begin(fileSize, U_FLASH)) { f.close(); fail(Update.errorString()); return; }
  Update.onProgress(onProgress);
  size_t written = Update.writeStream(f);
  f.close();
  if (written != fileSize) { fail("Write incomplete"); return; }
  if (!Update.end(true)) { fail(Update.errorString()); return; }

  pct = 100;
  state = DONE;
  draw();
  rd::flush();
  Serial.println("ota: update written, rebooting");
  delay(1200);
  ESP.restart();
}

void select() {
  switch (state) {
    case CHECK:  scan(); break;      // rescan
    case READY:  doFlash(); break;
    case FAILED: scan(); break;      // try again
    default:     break;              // FLASHING / DONE: ignore
  }
}

// BOOT returns to the System menu, except mid-flash (never reached: doFlash
// blocks) and on the reboot screen.
bool back() { return state == FLASHING || state == DONE; }

bool keepAwake() { return true; }

} // namespace ota
} // namespace

const AppSpec OTA_UPDATE_APP = {ota::enter, nullptr, ota::draw, nullptr,
    nullptr, ota::select, ota::back, ota::keepAwake, nullptr};
