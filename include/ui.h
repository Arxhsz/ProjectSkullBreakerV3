// Project Skull Breaker v3 — menu UI engine.
//
// The UI is a stack of menus driven by the rotary encoder:
//   turn       -> move the highlight up/down
//   short press -> open the highlighted item
//   long press  -> go back one level
//
// Menu CONTENT (labels, which items exist) lives in src/menus.cpp — edit
// that file to add/rename/remove entries. This header + src/ui.cpp are the
// generic engine and shouldn't need changing to add a menu entry.

#pragma once
#include <Arduino_GFX_Library.h>

enum class InputEvent : uint8_t { None, Next, Prev, Select, Back };

struct Menu;

// What happens when an item is opened.
enum class ItemKind : uint8_t {
  Submenu,     // opens another Menu (set `submenu`)
  Placeholder, // opens a "not built yet" screen — feature slot for later
  Brightness,  // built-in screen: knob adjusts backlight + NeoPixel
};

struct MenuItem {
  const char *label;
  ItemKind kind;
  const Menu *submenu; // only used when kind == Submenu, else nullptr
};

struct Menu {
  const char *title;
  const MenuItem *items;
  uint8_t count;
};

extern const Menu MAIN_MENU; // defined in src/menus.cpp

void uiBegin(Arduino_GFX *gfx);
void uiHandle(InputEvent ev);
void uiSetSdStatus(bool mounted);

// Provided by main.cpp (hardware side of the Brightness screen).
int getBrightness();
void setBrightness(int value);
