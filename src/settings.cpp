// Project Skull Breaker v3 — user preferences. See include/settings.h.

#include "settings.h"
#include <Preferences.h>
#include "render.h"

const Theme THEMES[THEME_COUNT] = {
    {"Toxic Yellow", 0xF5FF00},
    {"Toxic Green", 0x39FF14},
    {"Cosmic Purple", 0xB66CFF},
    {"Arctic Blue", 0x00D9FF},
    {"Crimson Red", 0xFF304F},
};

const char *const LAYOUT_NAMES[LAYOUT_COUNT] = {"Modern List", "Classic V2"};

Settings settings = {0, LAYOUT_MODERN, 200};
static Settings stored = settings;

static const char *NS = "sb3";

void settingsLoad() {
  Preferences p;
  if (p.begin(NS, true)) { // read-only; fails harmlessly on first boot
    settings.theme = p.getUChar("theme", settings.theme);
    settings.layout = p.getUChar("layout", settings.layout);
    settings.brightness = p.getUChar("bright", settings.brightness);
    p.end();
  }
  if (settings.theme >= THEME_COUNT) settings.theme = 0;
  if (settings.layout >= LAYOUT_COUNT) settings.layout = LAYOUT_MODERN;
  if (settings.brightness < 8) settings.brightness = 8;
  stored = settings;
}

void settingsSave() {
  if (settings.theme == stored.theme && settings.layout == stored.layout &&
      settings.brightness == stored.brightness)
    return;
  Preferences p;
  if (!p.begin(NS, false)) return;
  if (settings.theme != stored.theme) p.putUChar("theme", settings.theme);
  if (settings.layout != stored.layout) p.putUChar("layout", settings.layout);
  if (settings.brightness != stored.brightness) p.putUChar("bright", settings.brightness);
  p.end();
  stored = settings;
}

uint16_t accent565() { return rd::hex(THEMES[settings.theme].rgb); }
