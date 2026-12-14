// Project Skull Breaker v3 — menu UI.
//
// Controls: turn = move, encoder press = select, BOOT button = back.
// Modern List and Modern Compact, six themes, and dark/light mode.
//
// Menu CONTENT lives in src/ui/menus.cpp — edit that file to add/rename items
// or settings. Item kinds below cover everything a setting needs, so a new
// setting is usually just a new spec + one MenuItem line in menus.cpp.
// Rendering goes through include/render.h (anti-aliased, PSRAM framebuffer).

#pragma once
#include <stdint.h>
#include "gen/assets.h"

struct Menu;

// Pick one value from a list (theme, layout, timeout...). Saved on press.
struct OptionSpec {
  uint8_t count;
  const char *(*name)(int i);
  int (*get)();
  void (*set)(int i);       // called on press; should apply the change
  uint32_t (*swatch)(int i); // optional: color dot per option (0xRRGGBB), or nullptr
};

// A 0..255 value shown as a percentage (brightness...). Turn = live change.
struct SliderSpec {
  const char *hint;  // line under the title
  int min, step;     // max is 255
  int (*get)();
  void (*set)(int v); // live while turning; saved when leaving the screen
};

// On/off, flipped by pressing the row itself.
struct ToggleSpec {
  int (*get)();
  void (*set)(int on);
};

// A command. With `confirm` set, a "press again to confirm" screen is shown.
struct ActionSpec {
  const char *confirm;     // e.g. "Restore all settings?" or nullptr
  const char *(*run)();    // returns a short result message (toast), or nullptr
};

enum class ItemKind : uint8_t {
  Submenu,     // ref = const Menu*
  Placeholder, // feature slot: "Not built yet" screen (ref unused)
  Option,      // ref = const OptionSpec*
  Slider,      // ref = const SliderSpec*
  Toggle,      // ref = const ToggleSpec*
  Action,      // ref = const ActionSpec*
  About,       // device information
  StorageInfo, // SD card details
  App,         // ref = const AppSpec*: a feature screen with its own drawing
  AttackStub,  // UI-only attack mockup: shows "interface only, does not transmit"
};

// A feature screen (WiFi scanner, ...). It draws with include/ui_kit.h.
// The UI calls draw() whenever something changed; tick() runs every loop
// and returns true when the app needs a redraw. move/select get the knob;
// back() returns true if the app handled BOOT itself (e.g. went up one of
// its own levels), false to close the app (exit() is then called).
struct AppSpec {
  void (*enter)();
  void (*exit)();
  void (*draw)();
  bool (*tick)();
  void (*move)(int steps);
  void (*select)();
  bool (*back)();
  bool (*keepAwake)(); // optional: true = no screen saver / screen-off now
  void (*hold)(int which); // optional long-press: 0 = knob held, 1 = BOOT held
};

struct MenuItem {
  const char *label;
  const char *subtitle;  // second line in Modern List (may be nullptr)
  ItemKind kind;
  const void *ref;       // see ItemKind
  const AlphaMask *icon; // ICON_xxx array from gen/assets.h, or nullptr
};

enum class MenuLayout : uint8_t { List, NumberedList, Cards };

struct Menu {
  const char *title;
  const char *subtitle;
  const MenuItem *items;
  uint8_t count;
  MenuLayout layout = MenuLayout::List;
};

extern const Menu MAIN_MENU; // src/ui/menus.cpp

void uiBegin();
void uiOpenApp(const AppSpec *a); // open a feature app programmatically (e.g. the setup wizard)
void uiMove(int steps); // + = down / right
void uiSelect();
void uiBack();
void uiHold(int which); // long-press: 0 = knob, 1 = BOOT (only apps use it)
void uiTick();          // redraws if something changed (and runs icon animations)
void uiTimeFrames();    // log the next 20 render and flush times
void uiInvalidate();    // force a full redraw
void wakeForNotification(); // power on a timed-out display when a toast is posted
// Brief hardware status between icons. App feedback temporarily replaces footer hints.
int sleepRemainingSeconds(); // -1 if disabled, includes time until saver starts
void uiSystemNotice(const char *msg);
// Leading '!' marks an error. icon = 3-size icon set, or nullptr.
void uiToast(const char *msg, const AlphaMask *icon = nullptr);
void uiStorageChanged();       // SD mount state changed: refresh Files and show a toast
void uiBusy(const char *msg);  // full-screen "working" card, drawn and flushed now
void uiAppRedraw();            // an app's state changed: redraw on the next tick
bool uiKeepAwake();            // the open app wants the screen kept on
bool uiBackTap();              // poll BOOT now (for long attack loops)

// Provided by main.cpp
int getBrightness();
void setBrightness(int value);
void ledRefresh();   // re-apply LED settings to the onboard NeoPixel
void displayApply(); // re-apply invert / rotation to the panel
