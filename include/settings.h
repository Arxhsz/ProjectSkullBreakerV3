// Project Skull Breaker v3 — user preferences, saved in NVS (survive reboot).
#pragma once
#include <stdint.h>

struct Theme {
  const char *name;
  uint32_t rgb; // 0xRRGGBB
};

constexpr int THEME_COUNT = 6;
constexpr int THEME_WHITE = 5; // monochrome, like V2
extern const Theme THEMES[THEME_COUNT];

enum Layout : uint8_t { LAYOUT_MODERN, LAYOUT_MODERN_COMPACT, LAYOUT_COUNT };
extern const char *const LAYOUT_NAMES[LAYOUT_COUNT];

enum Mode : uint8_t { MODE_DARK = 0, MODE_LIGHT = 1, MODE_COUNT = 2 };
extern const char *const MODE_NAMES[MODE_COUNT];

constexpr int TIMEOUT_COUNT = 6;
extern const char *const TIMEOUT_NAMES[TIMEOUT_COUNT];
extern const uint16_t TIMEOUT_SECONDS[TIMEOUT_COUNT]; // 0 = never

// Screen saver: starts after SAVER_WAIT_SECONDS[saverWait] without input.
enum SaverStyle : uint8_t {
  SAVER_OFF = 0, SAVER_SKULL, SAVER_MATRIX, SAVER_STARS, SAVER_RADAR,
  SAVER_HYPER, SAVER_DRIFT, SAVER_BOUNCE, SAVER_GRID, SAVER_COUNT
}; // append only: stored as an index
extern const char *const SAVER_NAMES[SAVER_COUNT];
constexpr int SAVER_WAIT_COUNT = 5;
extern const char *const SAVER_WAIT_NAMES[SAVER_WAIT_COUNT];
extern const uint16_t SAVER_WAIT_SECONDS[SAVER_WAIT_COUNT];

// LED color: 0 = follow the theme, 1..THEME_COUNT = THEMES[i - 1].
constexpr int LED_COLOR_COUNT = THEME_COUNT + 1;
enum LedEffect : uint8_t { LED_SOLID = 0, LED_BREATHE = 1, LED_FLASH = 2, LED_EFFECT_COUNT = 3 };
extern const char *const LED_EFFECT_NAMES[LED_EFFECT_COUNT];

struct Settings {
  uint8_t theme;      // index into THEMES
  uint8_t layout;     // Layout
  uint8_t mode;       // Mode (dark / light UI)
  uint8_t brightness; // backlight 8..255
  uint8_t timeout;    // index into TIMEOUT_SECONDS
  uint8_t splash;     // 1 = play the boot animation
  uint8_t invert;     // 1 = invert panel colors
  uint8_t rotate;     // 1 = rotate 180 degrees
  uint8_t ledOn;      // onboard NeoPixel enabled
  uint8_t ledColor;   // see LED_COLOR_COUNT
  uint8_t ledBright;  // 0..255
  uint8_t ledEffect;  // LedEffect
  uint8_t saver;      // SaverStyle
  uint8_t saverWait;  // index into SAVER_WAIT_SECONDS
  uint8_t setupDone;  // 1 once the first-boot setup wizard has run
  char deviceName[24];// user-chosen name (shown in About; hostname)
};

extern Settings settings;
extern const Settings SETTINGS_DEFAULTS;

// Returns true if saved settings were found, false on first boot (defaults).
bool settingsLoad();
void settingsSave();     // writes only values that changed since last save
void settingsRestoreDefaults(); // resets everything and saves

uint16_t accent565();    // theme color for fills (selected card, progress bars)
uint16_t accentInk();    // theme color for text/icons on the background (readable in light mode)
uint16_t onAccent();     // text color that reads on top of accent565()
uint32_t ledColorRgb();  // the NeoPixel color (0xRRGGBB)
