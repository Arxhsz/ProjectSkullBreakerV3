// Project Skull Breaker v3 — MENU LAYOUT. Edit this file to change menus.
//
// How to edit:
//   - Rename an entry: change its label string.
//   - Add a feature slot: add a line { "Name", ItemKind::Placeholder, nullptr }.
//     It shows a "Not built yet" screen until the feature is written.
//   - Add a submenu: define its items + Menu ABOVE the menu that links to it,
//     then add { "Name", ItemKind::Submenu, &YOUR_MENU }.
// Labels: keep under ~22 characters so they fit on one row.

#include "ui.h"

#define COUNT(a) (uint8_t)(sizeof(a) / sizeof((a)[0]))

// ---- Radios ----
static const MenuItem RADIO_ITEMS[] = {
    {"Radio 1", ItemKind::Placeholder, nullptr},
    {"Radio 2", ItemKind::Placeholder, nullptr},
    {"Radio 3", ItemKind::Placeholder, nullptr},
};
static const Menu RADIO_MENU = {"Radios", RADIO_ITEMS, COUNT(RADIO_ITEMS)};

// ---- SD Card ----
static const MenuItem SD_ITEMS[] = {
    {"Browse Files", ItemKind::Placeholder, nullptr},
    {"Card Info", ItemKind::Placeholder, nullptr},
};
static const Menu SD_MENU = {"SD Card", SD_ITEMS, COUNT(SD_ITEMS)};

// ---- Settings ----
static const MenuItem SETTINGS_ITEMS[] = {
    {"Brightness", ItemKind::Brightness, nullptr},
    {"LED Color", ItemKind::Placeholder, nullptr},
    {"About", ItemKind::Placeholder, nullptr},
};
static const Menu SETTINGS_MENU = {"Settings", SETTINGS_ITEMS, COUNT(SETTINGS_ITEMS)};

// ---- Main menu (first screen after boot) ----
static const MenuItem MAIN_ITEMS[] = {
    {"Radios", ItemKind::Submenu, &RADIO_MENU},
    {"SD Card", ItemKind::Submenu, &SD_MENU},
    {"Tools", ItemKind::Placeholder, nullptr},
    {"Settings", ItemKind::Submenu, &SETTINGS_MENU},
};
const Menu MAIN_MENU = {"Skull Breaker", MAIN_ITEMS, COUNT(MAIN_ITEMS)};
