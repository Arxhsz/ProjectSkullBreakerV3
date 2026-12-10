// Project Skull Breaker v3 — menu UI.
//
// Controls: turn = move, encoder press = select, BOOT button = back.
// Two layouts (Settings > Appearance > Layout): Modern List and Classic V2.
// Five color themes (Settings > Appearance > Theme). Both are saved.
//
// Menu CONTENT lives in src/menus.cpp — edit that file to add/rename items.
// Rendering goes through include/render.h (anti-aliased, PSRAM framebuffer).

#pragma once
#include <stdint.h>
#include "gen/assets.h"

struct Menu;

enum class ItemKind : uint8_t {
  Submenu,      // opens another Menu (set `submenu`)
  Placeholder,  // feature slot: "Not built yet" screen
  Brightness,   // backlight + LED level
  ThemePicker,  // choose color theme
  LayoutPicker, // choose Modern List / Classic V2
  About,        // device info
};

struct MenuItem {
  const char *label;
  const char *subtitle;   // shown under the label in Modern List (may be nullptr)
  ItemKind kind;
  const Menu *submenu;    // only for ItemKind::Submenu
  const AlphaMask *icon;  // ICON_xxx array from gen/assets.h, or nullptr
};

struct Menu {
  const char *title;
  const char *subtitle;
  const MenuItem *items;
  uint8_t count;
};

extern const Menu MAIN_MENU; // src/menus.cpp

void uiBegin();
void uiMove(int steps); // + = down / right
void uiSelect();
void uiBack();
void uiTick();          // redraws if something changed
void uiInvalidate();    // force a redraw (e.g. after a debug capture)
void uiSetSdInfo(bool mounted, const char *desc);

// Provided by main.cpp
int getBrightness();
void setBrightness(int value);
void ledRefresh(); // re-apply theme color to the onboard NeoPixel
