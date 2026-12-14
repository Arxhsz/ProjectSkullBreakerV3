// Project Skull Breaker v3 — Tools menu apps (src/apps/app_tools.cpp).
//
// Utility screens linked from the Tools submenu in src/ui/menus.cpp:
//   DUCKY_APP        USB Rubber Ducky payload UI (interface only, no HID output)
//   FINDMY_APP       OpenHaystack / Apple Find My beacon (real BLE transmit)
//   TRACKER_SCAN_APP scan for nearby Find My / Tile / Samsung trackers (receive)
#pragma once
#include "ui.h"

extern const AppSpec DUCKY_APP;
extern const AppSpec FINDMY_APP;
extern const AppSpec TRACKER_SCAN_APP;
