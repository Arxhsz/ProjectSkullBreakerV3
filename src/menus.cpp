// Project Skull Breaker v3 — MENU LAYOUT. Edit this file to change menus.
//
// Each entry: { label, subtitle, kind, submenu, icon }
//   - Feature slot:  { "Name", "Short line", ItemKind::Placeholder, nullptr, ICON_xxx }
//     (shows "Not built yet" until the feature exists)
//   - Submenu:       define its items + Menu ABOVE the menu that links to it,
//                    then { "Name", "Short line", ItemKind::Submenu, &YOUR_MENU, ICON_xxx }
//   - icon may be nullptr. Available icons: see ICON_* in include/gen/assets.h
//     (add new ones in tools/gen_assets.py).
// Keep labels under ~18 characters, subtitles under ~30.

#include "ui.h"

#define COUNT(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

// ---- Settings > Appearance ----
static const MenuItem APPEARANCE_ITEMS[] = {
    {"Theme", "Accent color", ItemKind::ThemePicker, nullptr, ICON_THEME},
    {"Layout", "Menu style", ItemKind::LayoutPicker, nullptr, ICON_LAYOUT},
};
static const Menu APPEARANCE_MENU = {"Appearance", "Theme and menu layout",
                                     APPEARANCE_ITEMS, COUNT(APPEARANCE_ITEMS)};

// ---- Settings ----
static const MenuItem SETTINGS_ITEMS[] = {
    {"Appearance", "Theme and layout", ItemKind::Submenu, &APPEARANCE_MENU, ICON_APPEARANCE},
    {"Brightness", "Screen and LED", ItemKind::Brightness, nullptr, ICON_BRIGHTNESS},
    {"About", "Device information", ItemKind::About, nullptr, ICON_ABOUT},
};
static const Menu SETTINGS_MENU = {"Settings", "Adjust system options",
                                   SETTINGS_ITEMS, COUNT(SETTINGS_ITEMS)};

// ---- Main menu (first screen after boot) ----
static const MenuItem MAIN_ITEMS[] = {
    {"WiFi", "Wireless networks", ItemKind::Placeholder, nullptr, ICON_WIFI},
    {"Bluetooth", "BLE devices", ItemKind::Placeholder, nullptr, ICON_BLUETOOTH},
    {"2.4 GHz", "NRF24 radios", ItemKind::Placeholder, nullptr, ICON_RADIO},
    {"Tools", "Utilities", ItemKind::Placeholder, nullptr, ICON_TOOLS},
    {"Settings", "Appearance and system", ItemKind::Submenu, &SETTINGS_MENU, ICON_SETTINGS},
};
const Menu MAIN_MENU = {"Skull Breaker", "Choose a module", MAIN_ITEMS, COUNT(MAIN_ITEMS)};
