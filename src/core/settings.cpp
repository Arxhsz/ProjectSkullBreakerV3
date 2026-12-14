// Project Skull Breaker v3 — user preferences. See include/settings.h.

#include "settings.h"
#include <Preferences.h>
#include <string.h>
#include "render.h"

const Theme THEMES[THEME_COUNT] = {
    {"Toxic Yellow", 0xF5FF00},
    {"Toxic Green", 0x39FF14},
    {"Cosmic Purple", 0xB66CFF},
    {"Arctic Blue", 0x00D9FF},
    {"Crimson Red", 0xFF304F},
    {"Ghost White", 0xEEEEEE},
};

const char *const LAYOUT_NAMES[LAYOUT_COUNT] = {"Modern List", "Modern Compact"};
const char *const MODE_NAMES[MODE_COUNT] = {"Dark", "Light"};
// Index 0 must stay "Never" (stored values are indexes).
const char *const TIMEOUT_NAMES[TIMEOUT_COUNT] = {"Never", "15 sec", "30 sec", "1 min", "2 min", "5 min"};
const uint16_t TIMEOUT_SECONDS[TIMEOUT_COUNT] = {0, 15, 30, 60, 120, 300};
const char *const SAVER_NAMES[SAVER_COUNT] = {"Off",        "Skull",       "Matrix", "Starfield", "Radar",
                                             "Hyperspace", "Pixel Drift", "Bounce", "Retro Grid"};
const char *const SAVER_WAIT_NAMES[SAVER_WAIT_COUNT] = {"15 sec", "30 sec", "1 min", "2 min", "5 min"};
const uint16_t SAVER_WAIT_SECONDS[SAVER_WAIT_COUNT] = {15, 30, 60, 120, 300};
const char *const LED_EFFECT_NAMES[LED_EFFECT_COUNT] = {"Solid", "Breathe", "Flash on input"};

const Settings SETTINGS_DEFAULTS = {
    /*theme*/ 0, /*layout*/ LAYOUT_MODERN, /*mode*/ MODE_DARK, /*brightness*/ 200,
    /*timeout*/ 0, /*splash*/ 1, /*invert*/ 0, /*rotate*/ 0,
    /*ledOn*/ 1, /*ledColor*/ 0, /*ledBright*/ 120, /*ledEffect*/ LED_SOLID,
    /*saver*/ SAVER_SKULL, /*saverWait*/ 0, // 15 s
    /*setupDone*/ 0, /*deviceName*/ "Skull Breaker",
};

Settings settings = SETTINGS_DEFAULTS;
static Settings stored = settings;

static const char *NS = "sb3";

// NVS key per field. Keep keys stable: they are what's on existing devices.
struct Field {
  const char *key;
  uint8_t Settings::*ptr;
  uint8_t max; // valid values are 0..max-1 (0 = no check)
};
static const Field FIELDS[] = {
    {"theme", &Settings::theme, THEME_COUNT},
    {"layout2", &Settings::layout, LAYOUT_COUNT},
    {"mode", &Settings::mode, MODE_COUNT},
    {"bright", &Settings::brightness, 0},
    {"tmo", &Settings::timeout, TIMEOUT_COUNT}, // "timeout" = old list, see settingsLoad
    {"splash", &Settings::splash, 2},
    {"invert", &Settings::invert, 2},
    {"rotate", &Settings::rotate, 2},
    {"ledOn", &Settings::ledOn, 2},
    {"ledColor", &Settings::ledColor, LED_COLOR_COUNT},
    {"ledBright", &Settings::ledBright, 0},
    {"ledFx", &Settings::ledEffect, LED_EFFECT_COUNT},
    {"saver", &Settings::saver, SAVER_COUNT},
    {"saverWait", &Settings::saverWait, SAVER_WAIT_COUNT},
    {"setupOK", &Settings::setupDone, 2},
};

bool settingsLoad() {
  Preferences p;
  bool found = false;
  if (p.begin(NS, true)) { // read-only; fails harmlessly on first boot
    found = true;
    for (const Field &f : FIELDS) {
      uint8_t v = p.getUChar(f.key, settings.*f.ptr);
      if (f.max == 0 || v < f.max) settings.*f.ptr = v;
    }
    if (!p.isKey("layout2")) {
      const uint8_t previousLayout = p.getUChar("layout", 0);
      if (previousLayout == 1 || previousLayout == 2) settings.layout = LAYOUT_MODERN_COMPACT;
    }
    // Older firmware stored the screen-off timeout as "timeout" in a list
    // without "15 sec" (Never, 30s, 1m, 2m, 5m): shift it to the new list.
    if (!p.isKey("tmo") && p.isKey("timeout")) {
      uint8_t old = p.getUChar("timeout", 0);
      settings.timeout = old == 0 ? 0 : (old + 1 < TIMEOUT_COUNT ? old + 1 : TIMEOUT_COUNT - 1);
    }
    if (p.isKey("devname")) p.getString("devname", settings.deviceName, sizeof settings.deviceName);
    // A device that already has saved settings but no setup flag is an existing
    // unit: treat it as set up so the wizard only shows on a truly new device.
    if (!p.isKey("setupOK")) settings.setupDone = 1;
    p.end();
  }
  if (settings.brightness < 8) settings.brightness = 8;
  stored = settings;
  return found;
}

void settingsSave() {
  bool changed = strcmp(settings.deviceName, stored.deviceName) != 0;
  for (const Field &f : FIELDS) changed |= settings.*f.ptr != stored.*f.ptr;
  if (!changed) return;
  Preferences p;
  if (!p.begin(NS, false)) return;
  for (const Field &f : FIELDS)
    if (settings.*f.ptr != stored.*f.ptr) p.putUChar(f.key, settings.*f.ptr);
  if (strcmp(settings.deviceName, stored.deviceName) != 0) p.putString("devname", settings.deviceName);
  p.end();
  stored = settings;
}

void settingsRestoreDefaults() {
  settings = SETTINGS_DEFAULTS;
  settingsSave();
}

// ---- Colors ----
static float luma(uint32_t c) {
  return (0.2126f * ((c >> 16) & 0xFF) + 0.7152f * ((c >> 8) & 0xFF) + 0.0722f * (c & 0xFF)) / 255.f;
}

static uint32_t scaleRgb(uint32_t c, float k) {
  auto ch = [&](int s) { return (uint32_t)(((c >> s) & 0xFF) * k + 0.5f) << s; };
  return ch(16) | ch(8) | ch(0);
}

uint16_t accent565() {
  // Ghost White in light mode becomes near-black, like V2's light theme.
  if (settings.theme == THEME_WHITE && settings.mode == MODE_LIGHT) return rd::hex(0x18181B);
  return rd::hex(THEMES[settings.theme].rgb);
}

uint16_t accentInk() {
  if (settings.mode != MODE_LIGHT) return accent565();
  if (settings.theme == THEME_WHITE) return rd::hex(0x18181B);
  // Bright accents (yellow, green, cyan) are unreadable on white: darken
  // them until their luminance is about 0.38.
  uint32_t c = THEMES[settings.theme].rgb;
  float l = luma(c);
  return rd::hex(l > 0.38f ? scaleRgb(c, 0.38f / l) : c);
}

uint16_t onAccent() {
  if (settings.theme == THEME_WHITE && settings.mode == MODE_LIGHT) return rd::hex(0xFFFFFF);
  return luma(THEMES[settings.theme].rgb) > 0.5f ? rd::hex(0x0A0B0D) : rd::hex(0xFFFFFF);
}

uint32_t ledColorRgb() {
  int i = settings.ledColor == 0 ? settings.theme : settings.ledColor - 1;
  return THEMES[i].rgb;
}
