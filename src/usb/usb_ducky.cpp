#include "usb_ducky.h"
#include <Arduino.h>
#include <SD.h>
#include <string.h>
#include <strings.h>
#include "USB.h"
#include "USBHIDKeyboard.h"
#include "tusb.h"
#include "ui.h"

namespace usbDucky {
namespace {

USBHIDKeyboard kbd;
bool started = false;
volatile bool stopReq = false;
uint16_t charDelayMs = 12;

struct KeyName { const char *name; uint8_t code; };
const KeyName KEYS[] = {
    {"ENTER", KEY_RETURN}, {"RETURN", KEY_RETURN}, {"TAB", KEY_TAB},
    {"ESC", KEY_ESC}, {"ESCAPE", KEY_ESC}, {"BACKSPACE", KEY_BACKSPACE},
    {"DELETE", KEY_DELETE}, {"DEL", KEY_DELETE}, {"INSERT", KEY_INSERT},
    {"HOME", KEY_HOME}, {"END", KEY_END},
    {"PAGEUP", KEY_PAGE_UP}, {"PAGE_UP", KEY_PAGE_UP},
    {"PAGEDOWN", KEY_PAGE_DOWN}, {"PAGE_DOWN", KEY_PAGE_DOWN},
    {"UP", KEY_UP_ARROW}, {"UPARROW", KEY_UP_ARROW}, {"UP_ARROW", KEY_UP_ARROW},
    {"DOWN", KEY_DOWN_ARROW}, {"DOWNARROW", KEY_DOWN_ARROW}, {"DOWN_ARROW", KEY_DOWN_ARROW},
    {"LEFT", KEY_LEFT_ARROW}, {"LEFTARROW", KEY_LEFT_ARROW}, {"LEFT_ARROW", KEY_LEFT_ARROW},
    {"RIGHT", KEY_RIGHT_ARROW}, {"RIGHTARROW", KEY_RIGHT_ARROW}, {"RIGHT_ARROW", KEY_RIGHT_ARROW},
    {"CAPSLOCK", KEY_CAPS_LOCK}, {"CAPS_LOCK", KEY_CAPS_LOCK},
    {"MENU", KEY_MENU}, {"APP", KEY_MENU}, {"PRINTSCREEN", 0x46}, {"PRINT_SCREEN", 0x46},
    {"F1", KEY_F1}, {"F2", KEY_F2}, {"F3", KEY_F3}, {"F4", KEY_F4},
    {"F5", KEY_F5}, {"F6", KEY_F6}, {"F7", KEY_F7}, {"F8", KEY_F8},
    {"F9", KEY_F9}, {"F10", KEY_F10}, {"F11", KEY_F11}, {"F12", KEY_F12},
};
const int KEY_N = (int)(sizeof(KEYS) / sizeof(KEYS[0]));

int keyCode(const char *tok) {
  for (int i = 0; i < KEY_N; ++i)
    if (!strcasecmp(tok, KEYS[i].name)) return KEYS[i].code;
  return -1;
}

// Parse one whitespace-separated modifier token.
int modifier(const char *tok) {
  if (!strcasecmp(tok, "GUI") || !strcasecmp(tok, "WINDOWS") || !strcasecmp(tok, "WIN") ||
      !strcasecmp(tok, "COMMAND") || !strcasecmp(tok, "CMD"))
    return KEY_LEFT_GUI;
  if (!strcasecmp(tok, "CTRL") || !strcasecmp(tok, "CONTROL")) return KEY_LEFT_CTRL;
  if (!strcasecmp(tok, "ALT") || !strcasecmp(tok, "OPTION")) return KEY_LEFT_ALT;
  if (!strcasecmp(tok, "SHIFT")) return KEY_LEFT_SHIFT;
  return -1;
}

void typeText(const char *s) {
  for (; *s && !stopReq; ++s) {
    kbd.write((uint8_t)*s);
    delay(charDelayMs);
  }
}

void waitMs(uint32_t ms) {
  const uint32_t t0 = millis();
  while (millis() - t0 < ms && !stopReq) {
    delay(5);
    if (uiBackTap()) stopReq = true;
  }
}

// Execute one DuckyScript line. Returns false if the line was REPEAT (handled
// by the caller) and stores the repeat count in *repeat.
void execLine(char *line, int *repeat) {
  *repeat = 0;
  // trim
  while (*line == ' ' || *line == '\t') ++line;
  size_t n = strlen(line);
  while (n && (line[n - 1] == '\r' || line[n - 1] == '\n' || line[n - 1] == ' ' || line[n - 1] == '\t'))
    line[--n] = 0;
  if (!n || line[0] == '#' || !strncasecmp(line, "REM", 3)) return;

  char cmd[16] = {};
  int i = 0;
  while (line[i] && line[i] != ' ' && line[i] != '\t' && i < 15) { cmd[i] = line[i]; ++i; }

  if (!strcasecmp(cmd, "DELAY")) { waitMs((uint32_t)atol(line + i)); return; }
  if (!strcasecmp(cmd, "DEFAULT_DELAY") || !strcasecmp(cmd, "DEFAULTDELAY")) {
    long v = atol(line + i);
    charDelayMs = (uint16_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
    return;
  }
  if (!strcasecmp(cmd, "REPEAT")) { *repeat = (int)atol(line + i); return; }
  if (!strcasecmp(cmd, "STRING") || !strcasecmp(cmd, "STRINGLN")) {
    const char *text = line + i;
    while (*text == ' ') ++text;
    typeText(text);
    if (!strcasecmp(cmd, "STRINGLN")) { kbd.press(KEY_RETURN); kbd.releaseAll(); }
    return;
  }
  // Modifier/key combination, e.g. "GUI r", "CTRL ALT t", "ENTER".
  uint8_t mods[4] = {};
  int nmods = 0;
  char *save = nullptr;
  for (char *tok = strtok_r(line, " \t", &save); tok; tok = strtok_r(nullptr, " \t", &save)) {
    int m = modifier(tok);
    if (m >= 0) { if (nmods < 4) mods[nmods++] = (uint8_t)m; continue; }
    int k = keyCode(tok);
    if (k >= 0) {
      for (int j = 0; j < nmods; ++j) kbd.press(mods[j]);
      kbd.press((uint8_t)k);
      kbd.releaseAll();
      return;
    }
    if (strlen(tok) == 1) {
      for (int j = 0; j < nmods; ++j) kbd.press(mods[j]);
      kbd.write((uint8_t)tok[0]);
      kbd.releaseAll();
      return;
    }
  }
}

} // namespace

bool begin() {
  if (started) return true;
  USB.begin();
  delay(150);
  kbd.begin();
  delay(150);
  started = true;
  Serial.println("ducky: USB HID ready");
  return true;
}

bool ready() { return started; }

bool hostConnected() { return started && tud_mounted(); }

void stop() { stopReq = true; }

bool runFile(const char *path, void (*status)(const char *msg, int pct)) {
  if (!path || !path[0]) return false;
  begin();
  stopReq = false;

  // Wait for the target PC to enumerate us. Show it on screen and keep the
  // radios idle until then, like Flipper's "waiting for USB" state.
  if (!tud_mounted()) {
    if (status) status("Plug USB into target", 0);
    const uint32_t t0 = millis();
    while (!tud_mounted() && !stopReq && millis() - t0 < 120000) {
      delay(100);
      if (uiBackTap()) stopReq = true;
    }
    if (stopReq) { if (status) status("Stopped", 0); return true; }
  }

  // Count lines first so progress can be shown as a percentage.
  int total = 0;
  {
    File c = SD.open(path);
    if (c) {
      char tmp[220];
      while (c.available()) {
        size_t n = c.readBytesUntil('\n', tmp, sizeof tmp - 1);
        if (n) ++total;
      }
      c.close();
    }
  }
  if (total < 1) total = 1;

  File f = SD.open(path);
  if (!f) { Serial.printf("ducky: open %s failed\n", path); return false; }

  char line[220];
  char last[220] = {};
  int lineNo = 0;
  if (status) status("Typing", 0);
  while (f.available() && !stopReq) {
    size_t n = f.readBytesUntil('\n', line, sizeof line - 1);
    line[n] = 0;
    if (!n) continue;
    ++lineNo;
    if (status) status(line, (lineNo * 100) / total);
    int repeat = 0;
    char work[220];
    strncpy(work, line, sizeof work - 1);
    work[sizeof work - 1] = 0;
    execLine(work, &repeat);
    if (repeat > 1) {
      for (int r = 1; r < repeat && !stopReq; ++r) {
        strncpy(work, last, sizeof work - 1);
        work[sizeof work - 1] = 0;
        int ignored = 0;
        execLine(work, &ignored);
        waitMs(charDelayMs);
      }
    } else {
      strncpy(last, line, sizeof last - 1);
      last[sizeof last - 1] = 0;
    }
    if (uiBackTap()) stopReq = true;
    waitMs(charDelayMs);
  }
  f.close();
  kbd.releaseAll();
  if (status) status(stopReq ? "Stopped" : "Done", stopReq ? (lineNo * 100) / total : 100);
  return true;
}

} // namespace usbDucky
