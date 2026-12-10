// Project Skull Breaker v3 — user preferences, saved in NVS (survive reboot).
#pragma once
#include <stdint.h>

struct Theme {
  const char *name;
  uint32_t rgb; // 0xRRGGBB
};

constexpr int THEME_COUNT = 5;
extern const Theme THEMES[THEME_COUNT];

enum Layout : uint8_t { LAYOUT_MODERN = 0, LAYOUT_CLASSIC = 1, LAYOUT_COUNT = 2 };
extern const char *const LAYOUT_NAMES[LAYOUT_COUNT];

struct Settings {
  uint8_t theme;      // index into THEMES
  uint8_t layout;     // Layout
  uint8_t brightness; // backlight 0..255
};

extern Settings settings;

void settingsLoad();  // read from NVS, range-checked; defaults if missing
void settingsSave();  // writes only values that changed since last save
uint16_t accent565(); // active theme color as RGB565
