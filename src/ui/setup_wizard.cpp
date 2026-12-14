// Project Skull Breaker v3 — first-boot setup wizard.
//
// Runs once on a brand-new device (settings.setupDone == 0, set in settings.cpp):
// theme -> appearance -> device name -> SD card -> done. It is an ordinary
// AppSpec opened automatically from setup() via uiOpenApp(), so it reuses the
// normal input/redraw path. BOOT (back) is swallowed until setup finishes, so
// the wizard can't be escaped early; on the last step it saves and goes home.

#include <Arduino.h>
#include "apps.h"
#include "ui.h"
#include "ui_kit.h"
#include "settings.h"
#include "storage.h"
#include "knob_text.h"
#include "render.h"

namespace {
namespace wiz {

enum Step { WELCOME, THEME, APPEARANCE, NAME, SDCARD, DONE, STEP_COUNT };
int step;
KnobText kt;

void startName() {
  if (!settings.deviceName[0]) snprintf(settings.deviceName, sizeof settings.deviceName, "Skull Breaker");
  kt.begin(settings.deviceName, sizeof settings.deviceName);
}

void enter() { step = WELCOME; }

void drawHero(const char *line1, const char *line2) {
  const kit::Pal &p = kit::pal();
  const int cx = rd::W / 2;
  int y = kit::contentTop() + 6;
  rd::mask(LOGO_MID, cx - LOGO_MID.w / 2, y, p.text);
  y += LOGO_MID.h + 10;
  rd::mask(WORDMARK_V3, cx - WORDMARK_V3.w / 2, y, kit::accent());
  y += WORDMARK_V3.h + 20;
  if (line1) { rd::textCentered(kit::fBody(), cx, y, line1, p.text); y += 30; }
  if (line2) rd::textCentered(kit::fSmall(), cx, y, line2, p.text2);
}

void draw() {
  const kit::Pal &p = kit::pal();
  const int cx = rd::W / 2;
  char prog[16];
  snprintf(prog, sizeof prog, "Step %d of %d", step + 1, (int)STEP_COUNT - 1);

  switch (step) {
    case WELCOME:
      kit::header("Welcome", "Let's set up your device");
      drawHero("Project Skull Breaker", "Press to begin");
      kit::footer(nullptr, "begin", false);
      break;

    case THEME: {
      kit::header("Accent theme", prog);
      const uint16_t c = rd::hex(THEMES[settings.theme].rgb);
      const int cy = kit::contentTop() + 70;
      rd::fillCircle(cx, cy, 46, c);
      rd::textCentered(kit::fBig(), cx, cy + 70, THEMES[settings.theme].name, p.text);
      rd::textCentered(kit::fSmall(), cx, cy + 118, "Turn to change the accent colour", p.text3);
      kit::footer("change", "next", true);
      break;
    }

    case APPEARANCE: {
      kit::header("Appearance", prog);
      const bool light = settings.mode == MODE_LIGHT;
      const int y = kit::contentTop() + 40;
      rd::textCentered(kit::fBig(), cx, y, light ? "Light" : "Dark", p.text);
      rd::textCentered(kit::fSmall(), cx, y + 60, "Turn to switch light / dark", p.text3);
      kit::footer("switch", "next", true);
      break;
    }

    case NAME:
      kt.draw("Name your device");
      break;

    case SDCARD: {
      const StorageInfo &s = storageInfo();
      kit::header("SD card", prog);
      if (s.mounted)
        kit::message(ICON_SD, "Card ready", s.desc, kit::ink());
      else
        kit::message(ICON_SD_X, "No card", "Insert a FAT32 card, or skip", kit::ink());
      kit::footer(nullptr, s.mounted ? "next" : "skip", true);
      break;
    }

    case DONE: {
      kit::header("All set", "Setup complete");
      char line[40];
      snprintf(line, sizeof line, "\"%s\"", settings.deviceName);
      drawHero(line, "Press to start");
      kit::footer(nullptr, "finish", false);
      break;
    }
  }
}

void move(int steps) {
  switch (step) {
    case THEME: {
      int t = (int)settings.theme + steps;
      t %= THEME_COUNT; if (t < 0) t += THEME_COUNT;
      settings.theme = (uint8_t)t;
      break;
    }
    case APPEARANCE:
      if (steps) settings.mode = settings.mode == MODE_LIGHT ? MODE_DARK : MODE_LIGHT;
      break;
    case NAME:
      kt.move(steps);
      break;
    default:
      break;
  }
}

void select() {
  switch (step) {
    case WELCOME:    step = THEME; break;
    case THEME:      step = APPEARANCE; break;
    case APPEARANCE: startName(); step = NAME; break;
    case NAME:       if (kt.press()) { if (storageInfo().mounted) storageSetupFolders(); step = SDCARD; } break;
    case SDCARD:     step = DONE; break;
    case DONE:
      settings.setupDone = 1;
      settingsSave();
      uiBegin(); // closes the wizard and returns to the main menu
      break;
  }
}

bool back() {
  // Swallow BOOT so the wizard can't be left before it finishes; step back instead.
  if (step > WELCOME) {
    step = (step == SDCARD) ? NAME : step - 1;
    if (step == NAME) startName();
  }
  return true;
}

bool keepAwake() { return true; } // never sleep or start the saver mid-setup

} // namespace wiz
} // namespace

const AppSpec SETUP_WIZARD_APP = {wiz::enter, nullptr, wiz::draw, nullptr,
    wiz::move, wiz::select, wiz::back, wiz::keepAwake, nullptr};
