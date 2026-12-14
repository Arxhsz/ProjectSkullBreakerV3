// Project Skull Breaker v3 — Tools menu apps.
//
//   DUCKY_APP        USB Rubber Ducky payload browser. INTERFACE ONLY — it does
//                    not drive USB HID and types nothing. It lays out the
//                    operator UI (payload list + script preview) so the feature
//                    slot is real; wiring to a HID gadget is a separate job.
//   FINDMY_APP       OpenHaystack / Apple Find My beacon. REAL BLE transmit, so
//                    the user can locate THIS device on Apple's Find My network
//                    with their own key. Keeps broadcasting while idle (screen
//                    blanks, radio stays up). Locating needs OpenHaystack /
//                    macless-haystack + the matching private key on a Mac.
//   TRACKER_SCAN_APP Passive scan for nearby trackers (Apple Find My, Tile,
//                    Samsung SmartTag). Receive only.
//
// Use only on equipment you own or are authorized to test.
#include <Arduino.h>
#include <string.h>
#include <math.h>
#include <SD.h>
#include <esp_random.h>

#include "tools.h"
#include "ui.h"
#include "ui_kit.h"
#include "render.h"
#include "ble_sniff.h"
#include "storage.h"
#include "usb_ducky.h"

namespace {

// ===================================================== USB Rubber Ducky (UI)
namespace ducky {

// DuckyScript browser: every .txt under /usb/ducky (and its per-OS folders).
// Select one to type it over native USB HID. BOOT stops a running script.
struct Item { char name[36]; char path[80]; };
constexpr int MAX_ITEMS = 32;
Item items[MAX_ITEMS];
int count = 0;
int sel = 0, top = 0;
bool running = false;
char statusLine[44] = {};

void scan() {
  count = 0;
  static const char *DIRS[] = {"/usb/ducky", "/usb/ducky/windows",
                               "/usb/ducky/macos", "/usb/ducky/linux"};
  for (unsigned d = 0; d < sizeof(DIRS) / sizeof(DIRS[0]); ++d) {
    File dir = SD.open(DIRS[d]);
    if (!dir || !dir.isDirectory()) continue;
    for (File f = dir.openNextFile(); f && count < MAX_ITEMS; f = dir.openNextFile()) {
      if (!f.isDirectory()) {
        const char *n = f.name();
        const char *slash = strrchr(n, '/');
        if (slash) n = slash + 1;
        const int len = (int)strlen(n);
        if (len > 4 && !strcasecmp(n + len - 4, ".txt") && strlen(n) < sizeof items[0].name) {
          snprintf(items[count].name, sizeof items[0].name, "%s", n);
          snprintf(items[count].path, sizeof items[0].path, "%s/%s", DIRS[d], n);
          ++count;
        }
      }
      f.close();
    }
    dir.close();
  }
  if (sel >= count) sel = count ? count - 1 : 0;
  Serial.printf("ducky: %d scripts on SD\n", count);
}

int progress = 0;

void drawRun() {
  const kit::Pal &p = kit::pal();
  const bool usb = usbDucky::hostConnected();
  // Clear the whole body BEFORE the header: this screen draws raw text/bars, so
  // otherwise both the payload list and the previous header title bleed through.
  // y 0..31 is the status bar (left intact); 443 is the footer divider.
  rd::fillRect(0, 32, rd::W, 443 - 32, p.bg);
  kit::header(items[sel].name, usb ? "USB connected  /  typing" : "Waiting for USB");
  int y = kit::contentTop() + 8;

  char pct[8];
  snprintf(pct, sizeof pct, "%d%%", progress);
  rd::text(kit::fBody(), 16, y, pct, usb ? p.text : p.text3);
  rd::text(kit::fSmall(), rd::W - 150, y + 2,
           usb ? "HID ready" : "Plug into target PC", usb ? (uint16_t)0x3DCA : (uint16_t)0xFDC4);

  // Progress bar
  const int barW = rd::W - 32;
  y += kit::fBody().ascent + 8;
  rd::fillRoundRect(16, y, barW, 18, 9, p.border);
  const int fill = (barW - 4) * progress / 100;
  if (fill > 2) rd::fillRoundRect(18, y + 2, fill, 14, 7, kit::accent());
  y += 26;

  // Current DuckyScript line (or the wait message).
  char line[44];
  snprintf(line, sizeof line, "%.40s", statusLine);
  rd::text(kit::fSmall(), 16, y + 4, "LINE", p.text3);
  rd::text(kit::fBody(), 16, y + 20, line, p.text);
  rd::text(kit::fSmall(), 16, kit::contentBottom() - 18, "BOOT stops", p.text3);
  kit::footer(nullptr, nullptr, true);
}

void onStatus(const char *msg, int pctv) {
  snprintf(statusLine, sizeof statusLine, "%s", msg);
  progress = pctv;
  drawRun();          // runFile blocks the UI loop, so draw + flush here
  rd::flushAll();
}

bool usbWas = false;

void enter() {
  sel = 0;
  top = 0;
  running = false;
  progress = 0;
  statusLine[0] = 0;
  usbDucky::begin();     // so the header can show connected / not plugged
  usbWas = usbDucky::hostConnected();
  scan();
}
void leave() { if (running) usbDucky::stop(); }

void rowAt(int i, kit::Row &r) {
  r.icon = ICON_FILE;
  r.label = items[i].name;
  const char *sub = strstr(items[i].path, "/windows/") ? "Windows"
                  : strstr(items[i].path, "/macos/")   ? "macOS"
                  : strstr(items[i].path, "/linux/")   ? "Linux" : "DuckyScript";
  r.sub = sub;
  r.trail = kit::TR_CHEVRON;
}

void draw() {
  if (running) { drawRun(); return; }
  if (!count) {
    kit::message(ICON_FILE, "No payloads",
                 "Put DuckyScript .txt files in /usb/ducky", kit::accent());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  kit::header("USB Rubber Ducky",
              usbDucky::hostConnected() ? "USB ready  /  select to type"
                                         : "Plug USB into target PC");
  kit::list(sel, top, count, rowAt);
  kit::footer("move", "run", true);
}

bool tick() {
  if (running) return false;
  const bool now = usbDucky::hostConnected();
  if (now != usbWas) { usbWas = now; return true; }
  return false;
}

void move(int steps) {
  if (running || !count) return;
  sel = constrain(sel + steps, 0, count - 1);
}
void select() {
  if (running || !count) return;
  running = true;
  statusLine[0] = 0;
  uiAppRedraw();
  usbDucky::begin();
  usbDucky::runFile(items[sel].path, onStatus);
  running = false;
  uiAppRedraw();
}
bool back() {
  if (running) { usbDucky::stop(); return true; }
  return false;
}
} // namespace ducky

// ========================================================= Find My beacon (TX)
namespace findmy {

constexpr int KEY_LEN = 28;
constexpr int ADV_LEN = 31;
constexpr int MAX_FILES = 14;
constexpr uint32_t DIM_MS = 20000; // blank the screen after this idle, keep TX
constexpr uint16_t ADV_INTERVAL_MS = 1000;

enum State : uint8_t { PICK, RUN };
State state = PICK;

char files[MAX_FILES][40];
int fileCount = 0;      // SD key files found
int sel = 0, top = 0;   // list index: 0 = test beacon, 1..fileCount = files
int listCount = 1;

bool broadcasting = false;
char sourceName[40] = "";
uint8_t addr[6];
uint32_t startedMs = 0;

// screen-off-while-broadcasting bookkeeping
int savedBright = 128;
bool screenDark = false;
uint32_t lastTouch = 0;
uint32_t lastDraw = 0;

int b64val(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A';
  if (c >= 'a' && c <= 'z') return c - 'a' + 26;
  if (c >= '0' && c <= '9') return c - '0' + 52;
  if (c == '+') return 62;
  if (c == '/') return 63;
  return -1;
}
// Decode base64 `in` into out; returns bytes written, or -1 on bad input.
int b64decode(const char *in, int inlen, uint8_t *out, int outcap) {
  int acc = 0, bits = 0, n = 0;
  for (int i = 0; i < inlen; ++i) {
    char c = in[i];
    if (c == '=' ) break;
    if (c == '\r' || c == '\n' || c == ' ' || c == '\t') continue;
    int v = b64val(c);
    if (v < 0) return -1;
    acc = (acc << 6) | v;
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      if (n >= outcap) return -1;
      out[n++] = (uint8_t)((acc >> bits) & 0xFF);
    }
  }
  return n;
}

void scanFiles() {
  fileCount = 0;
  if (!storageInfo().mounted) return;
  DirEntry ents[MAX_FILES];
  int n = storageList("/findmy", ents, MAX_FILES);
  if (n <= 0) return;
  for (int i = 0; i < n && fileCount < MAX_FILES; ++i) {
    if (ents[i].dir) continue;
    strncpy(files[fileCount], ents[i].name, sizeof files[0] - 1);
    files[fileCount][sizeof files[0] - 1] = '\0';
    ++fileCount;
  }
}

bool loadKeyFile(const char *name, uint8_t key[KEY_LEN]) {
  char path[80];
  snprintf(path, sizeof path, "/findmy/%s", name);
  File f = SD.open(path, FILE_READ);
  if (!f) return false;
  size_t sz = f.size();
  bool ok = false;
  if (sz == (size_t)KEY_LEN) {
    ok = f.read(key, KEY_LEN) == KEY_LEN;
  } else {
    char txt[80];
    int got = f.read((uint8_t *)txt, sizeof txt - 1);
    if (got > 0) {
      txt[got] = '\0';
      ok = b64decode(txt, got, key, KEY_LEN) == KEY_LEN;
    }
  }
  f.close();
  return ok;
}

void buildAdv(const uint8_t key[KEY_LEN], uint8_t adv[ADV_LEN], uint8_t a[6]) {
  // OpenHaystack / Apple offline-finding advertisement.
  adv[0] = 0x1e;             // AD length (30 bytes follow)
  adv[1] = 0xff;             // manufacturer specific data
  adv[2] = 0x4c; adv[3] = 0x00; // Apple company id
  adv[4] = 0x12;             // offline finding type
  adv[5] = 0x19;             // length of following data (25)
  adv[6] = 0x00;             // status
  memcpy(&adv[7], &key[6], 22); // public key bytes 6..27
  adv[29] = key[0] >> 6;     // top two bits of key[0]
  adv[30] = 0x00;            // hint
  // static-random address carries key[0..5]; top two bits of the MSB are forced
  // to 0b11 by the controller (OpenHaystack sets them here too).
  a[0] = key[0] | 0xc0;
  a[1] = key[1]; a[2] = key[2]; a[3] = key[3]; a[4] = key[4]; a[5] = key[5];
}

void wake() {
  if (screenDark) { setBrightness(savedBright); screenDark = false; uiAppRedraw(); }
  lastTouch = millis();
}

void stopTx() {
  if (broadcasting) { bleAdvStop(); broadcasting = false; }
  if (screenDark) { setBrightness(savedBright); screenDark = false; }
}

bool startFromKey(const uint8_t key[KEY_LEN], const char *label) {
  uint8_t adv[ADV_LEN];
  buildAdv(key, adv, addr);
  if (!bleHostStart()) { uiToast("!BLE host failed", ICON_BLUETOOTH); return false; }
  bleAdvStop();
  if (!bleAdvStartExact(adv, ADV_LEN, addr, false, ADV_INTERVAL_MS)) {
    uiToast("!BLE adv failed", ICON_BLUETOOTH);
    return false;
  }
  broadcasting = true;
  strncpy(sourceName, label, sizeof sourceName - 1);
  sourceName[sizeof sourceName - 1] = '\0';
  startedMs = millis();
  state = RUN;
  lastTouch = millis();
  screenDark = false;
  return true;
}

void enter() {
  savedBright = getBrightness();
  state = PICK;
  sel = top = 0;
  broadcasting = false;
  screenDark = false;
  scanFiles();
  listCount = 1 + fileCount;
}
void leave() { stopTx(); }

void rowAt(int i, kit::Row &r) {
  if (i == 0) {
    r.icon = ICON_PULSE;
    r.label = "Test beacon";
    r.sub = "Random key  /  verify TX only";
  } else {
    r.icon = ICON_FILE;
    r.label = files[i - 1];
    r.sub = "Key on SD  /  locatable";
  }
  r.trail = kit::TR_CHEVRON;
}

void drawPick() {
  char sub[64];
  if (!storageInfo().mounted)
    snprintf(sub, sizeof sub, "No SD  /  test beacon only");
  else
    snprintf(sub, sizeof sub, "%d key%s in /findmy", fileCount, fileCount == 1 ? "" : "s");
  kit::header("Find My beacon", sub);
  kit::list(sel, top, listCount, rowAt);
  kit::footer("move", "start", true);
}

void drawRun() {
  if (screenDark) return; // blanked while broadcasting; nothing to draw
  uint32_t secs = (millis() - startedMs) / 1000;
  char sub[48];
  snprintf(sub, sizeof sub, "Broadcasting  /  %lum %02lus",
           (unsigned long)(secs / 60), (unsigned long)(secs % 60));
  kit::header("Find My beacon", sub);

  const char *keys[] = {"Source", "Address", "Interval", "Payload"};
  char v[4][28];
  snprintf(v[0], 28, "%.27s", sourceName);
  snprintf(v[1], 28, "%02X:%02X:%02X:%02X:%02X:%02X",
           addr[0], addr[1], addr[2], addr[3], addr[4], addr[5]);
  snprintf(v[2], 28, "%u ms", (unsigned)ADV_INTERVAL_MS);
  snprintf(v[3], 28, "Apple 0x12  /  31 B");
  int y = kit::infoTable(kit::contentTop() + 6, keys, v, 4, 0);

  const kit::Pal &pl = kit::pal();
  y += 10;
  rd::text(kit::fSmall(), 16, y, "Locate from a Mac with OpenHaystack /", pl.text2);
  y += kit::fSmall().ascent + kit::fSmall().descent + 2;
  rd::text(kit::fSmall(), 16, y, "macless-haystack and your private key.", pl.text2);
  y += kit::fSmall().ascent + kit::fSmall().descent + 6;
  rd::text(kit::fSmall(), 16, y, "Screen blanks when idle; radio stays up.", pl.text3);

  kit::footer(nullptr, "stop", true);
}

void draw() { if (state == PICK) drawPick(); else drawRun(); }

bool tick() {
  if (state != RUN) return false;
  uint32_t now = millis();
  if (!screenDark && now - lastTouch > DIM_MS) {
    setBrightness(0);
    screenDark = true;
    return false;
  }
  if (screenDark) return false;
  if (now - lastDraw < 500) return false;
  lastDraw = now;
  return true; // refresh the elapsed timer
}

void move(int steps) {
  if (state != PICK) { wake(); return; }
  sel = constrain(sel + steps, 0, listCount - 1);
}
void select() {
  if (state == RUN) { wake(); return; }
  if (sel == 0) {
    uint8_t key[KEY_LEN];
    for (int i = 0; i < KEY_LEN; ++i) key[i] = (uint8_t)esp_random();
    startFromKey(key, "Test (random)");
    return;
  }
  uint8_t key[KEY_LEN];
  if (!loadKeyFile(files[sel - 1], key)) {
    uiToast("!Bad key file (need 28 B)", ICON_SD_X);
    return;
  }
  startFromKey(key, files[sel - 1]);
}
bool back() {
  if (state == RUN) {
    if (screenDark) { wake(); return true; } // first press just wakes the screen
    stopTx();
    state = PICK;
    return true; // stay in the app, back at the picker
  }
  return false;
}
bool keepAwake() { return broadcasting; }
} // namespace findmy

// ======================================================= Tracker scanner (RX)
namespace tracker {

constexpr int MAX_HITS = 32;
struct Hit {
  uint8_t addr[6];
  int8_t rssi;
  uint16_t count;
  const char *kind;
  uint32_t lastSeen;
};
Hit hits[MAX_HITS];
int hitCount = 0;
int sel = 0, top = 0;
bool running = false;
bool changed = false;
uint32_t lastDraw = 0;

// --- selected-device finder (closeness meter + warmer/colder arrow) ---
bool inDetail = false;
uint8_t detailAddr[6];
const char *detailKind = "";
float smFast = 0, smSlow = 0; // fast + slow RSSI averages; their gap = trend
bool haveSm = false;
uint32_t detSample = 0;   // hits[].lastSeen of the last sample folded in
uint32_t detLastSeen = 0;

int findHit(const uint8_t a[6]) {
  for (int i = 0; i < hitCount; ++i)
    if (!memcmp(hits[i].addr, a, 6)) return i;
  return -1;
}
float estMeters(float rssi) {
  // log-distance path loss, TxPower@1m ~ -59 dBm, n ~ 2.5. A rough estimate.
  float d = powf(10.0f, (-59.0f - rssi) / (10.0f * 2.5f));
  if (d < 0.2f) d = 0.2f;
  if (d > 60.0f) d = 60.0f;
  return d;
}
void triUp(int cx, int topY, int h, int halfW, uint16_t c) {
  for (int k = 0; k < h; ++k) {
    int w = halfW * k / h;
    rd::fillRect(cx - w, topY + k, 2 * w + 1, 1, c);
  }
}
void triDown(int cx, int topY, int h, int halfW, uint16_t c) {
  for (int k = 0; k < h; ++k) {
    int w = halfW * (h - k) / h;
    rd::fillRect(cx - w, topY + k, 2 * w + 1, 1, c);
  }
}

// Classify one advertisement's AD structures. Returns a tracker label or null.
const char *classify(const uint8_t *buf, int len) {
  int i = 0;
  while (i + 1 < len) {
    int adlen = buf[i];
    if (adlen == 0) break;
    if (i + 1 + adlen > len) break;
    uint8_t type = buf[i + 1];
    const uint8_t *d = &buf[i + 2];
    int dl = adlen - 1;
    if (type == 0xFF && dl >= 3 && d[0] == 0x4C && d[1] == 0x00) {
      if (d[2] == 0x12) return "Apple Find My"; // offline finding
    } else if (type == 0x16 && dl >= 2) {
      uint16_t uuid = (uint16_t)d[0] | ((uint16_t)d[1] << 8);
      if (uuid == 0xFD5A) return "Samsung SmartTag";
      if (uuid == 0xFEED) return "Tile";
    }
    i += 1 + adlen;
  }
  return nullptr;
}

void add(const uint8_t a[6], int8_t rssi, const char *kind) {
  for (int i = 0; i < hitCount; ++i) {
    if (!memcmp(hits[i].addr, a, 6)) {
      hits[i].rssi = rssi;
      hits[i].kind = kind;
      hits[i].lastSeen = millis();
      if (hits[i].count < 65000) ++hits[i].count;
      changed = true;
      return;
    }
  }
  if (hitCount >= MAX_HITS) return;
  Hit &h = hits[hitCount++];
  memcpy(h.addr, a, 6);
  h.rssi = rssi;
  h.count = 1;
  h.kind = kind;
  h.lastSeen = millis();
  changed = true;
}

void enter() {
  hitCount = 0;
  sel = top = 0;
  inDetail = false;
  haveSm = false;
  changed = true;
  bleSurveyStart(false);
  running = bleCaptureBegin();
  lastDraw = millis();
}
void leave() {
  bleSurveyStop();
  bleCaptureEnd();
  running = false;
}

bool tick() {
  if (!running) return false;
  bleSurveyPoll();
  BleCapFrame f;
  int pulled = 0;
  while (pulled < 32 && bleCapturePull(f)) {
    ++pulled;
    const char *kind = classify(f.buf, f.len);
    if (kind) add(f.addr, f.rssi, kind);
  }
  if (inDetail) {
    int hi = findHit(detailAddr);
    if (hi >= 0 && hits[hi].lastSeen != detSample) {
      detSample = detLastSeen = hits[hi].lastSeen;
      float s = hits[hi].rssi;
      if (!haveSm) { smFast = smSlow = s; haveSm = true; }
      else { smFast = smFast * 0.6f + s * 0.4f; smSlow = smSlow * 0.9f + s * 0.1f; }
      changed = true;
    }
  }
  const uint32_t gap = inDetail ? 300u : 250u;
  if (millis() - lastDraw < gap) return false;
  if (!changed && !inDetail) return false;
  lastDraw = millis();
  changed = false;
  return true;
}

void rowAt(int i, kit::Row &r) {
  static char label[24], sub[56];
  const Hit &h = hits[i];
  snprintf(label, sizeof label, "%02X:%02X:%02X:%02X:%02X:%02X",
           h.addr[5], h.addr[4], h.addr[3], h.addr[2], h.addr[1], h.addr[0]);
  snprintf(sub, sizeof sub, "%s  /  %d dBm  /  x%u", h.kind, (int)h.rssi,
           (unsigned)h.count);
  r.icon = ICON_RADIO;
  r.label = label;
  r.sub = sub;
  r.trail = kit::TR_NONE;
}

// Finder screen for one selected tracker: closeness meter + warmer/colder arrow.
void drawDetail() {
  int hi = findHit(detailAddr);
  char title[24];
  snprintf(title, sizeof title, "%02X:%02X:%02X:%02X:%02X:%02X",
           detailAddr[5], detailAddr[4], detailAddr[3], detailAddr[2],
           detailAddr[1], detailAddr[0]);
  kit::header(title, detailKind);
  const kit::Pal &pl = kit::pal();
  const uint16_t GREEN = rd::hex(0x33cc66), AMBER = rd::hex(0xf0a030);
  const int cx = rd::W / 2;
  int y = kit::contentTop() + 10;

  const bool lost = hi < 0 || !haveSm || millis() - detLastSeen > 4000;
  if (lost) {
    triDown(cx, y, 34, 26, pl.text3);
    rd::textCentered(kit::fBody(), cx, y + 44, "Searching for signal...", pl.text2);
  } else {
    const float trend = smFast - smSlow; // positive = getting closer
    const char *word;
    uint16_t col;
    if (trend > 1.2f) { word = "Getting closer"; col = GREEN; triUp(cx, y, 34, 26, col); }
    else if (trend < -1.2f) { word = "Getting farther"; col = AMBER; triDown(cx, y, 34, 26, col); }
    else { word = "Hold steady"; col = pl.text2; rd::fillRect(cx - 26, y + 14, 53, 6, col); }
    rd::textCentered(kit::fBody(), cx, y + 44, word, col);
  }
  y += 74;

  // Big live signal number + rough distance.
  const float rssi = haveSm ? smFast : (hi >= 0 ? (float)hits[hi].rssi : -100.0f);
  char big[12];
  snprintf(big, sizeof big, "%d", (int)lroundf(rssi));
  rd::textCentered(kit::fBig(), cx, y, big, lost ? pl.text3 : kit::ink());
  const int uy = y + kit::fBig().ascent + 4;
  rd::textCentered(kit::fSmall(), cx, uy, "dBm", pl.text3);
  if (!lost) {
    char est[24];
    snprintf(est, sizeof est, "~%.1f m (estimate)", estMeters(smFast));
    rd::textCentered(kit::fSmall(), cx, uy + 18, est, pl.text2);
  }
  y = uy + 44;

  // Closeness bar: Far (left) -> Near (right).
  const int bx = 28, bw = rd::W - 56, bh = 18;
  rd::fillRoundRect(bx, y, bw, bh, 9, pl.surf);
  if (!lost) {
    float frac = (smFast + 95.0f) / 50.0f; // -95..-45 dBm -> 0..1
    if (frac < 0.03f) frac = 0.03f;
    if (frac > 1.0f) frac = 1.0f;
    rd::fillRoundRect(bx, y, (int)(bw * frac), bh, 9, kit::accent());
  }
  rd::text(kit::fSmall(), bx, y + bh + 6, "Far", pl.text3);
  rd::textRight(kit::fSmall(), bx + bw, y + bh + 6, "Near", pl.text3);

  rd::textCentered(kit::fSmall(), cx, kit::contentBottom() - 16,
                   "Signal only, not a compass — walk to home in.", pl.text3);
  kit::footer(nullptr, nullptr, true);
}

void draw() {
  if (inDetail) { drawDetail(); return; }
  char sub[48];
  snprintf(sub, sizeof sub, "%d found  /  Find My, Tile, Samsung", hitCount);
  kit::header("Find My tracker", sub);
  if (!running || bleSurveyStatus() == BleSurveyStatus::Failed) {
    kit::message(ICON_RADIO, "BLE unavailable", "Could not start scan", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  if (hitCount == 0) {
    const bool starting = bleSurveyStatus() == BleSurveyStatus::Starting;
    kit::message(ICON_RADIO, starting ? "Starting BLE..." : "Scanning",
                 "Listening for nearby trackers", kit::ink());
    kit::footer(nullptr, nullptr, true);
    return;
  }
  if (sel >= hitCount) sel = hitCount - 1;
  kit::list(sel, top, hitCount, rowAt);
  kit::footer("move", "find", true);
}

void move(int steps) {
  if (inDetail || hitCount == 0) return;
  sel = constrain(sel + steps, 0, hitCount - 1);
}
void select() {
  if (inDetail || hitCount == 0) return;
  memcpy(detailAddr, hits[sel].addr, 6);
  detailKind = hits[sel].kind;
  haveSm = false;
  detSample = 0;
  detLastSeen = millis();
  inDetail = true;
  changed = true;
}
bool back() {
  if (inDetail) { inDetail = false; return true; }
  return false;
}
} // namespace tracker

} // namespace

const AppSpec DUCKY_APP = {ducky::enter, ducky::leave, ducky::draw, ducky::tick,
                          ducky::move, ducky::select, ducky::back, nullptr, nullptr};

const AppSpec FINDMY_APP = {findmy::enter, findmy::leave, findmy::draw, findmy::tick,
                           findmy::move, findmy::select, findmy::back,
                           findmy::keepAwake, nullptr};

const AppSpec TRACKER_SCAN_APP = {tracker::enter, tracker::leave, tracker::draw,
                                 tracker::tick, tracker::move, tracker::select,
                                 tracker::back, [] { return tracker::running; }, nullptr};
