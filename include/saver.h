// Project Skull Breaker v3 — screen savers.
//
// main.cpp starts the saver after settings.saverWait of no input (if
// settings.saver != Off) and stops it on any input (that input is
// swallowed, like waking the screen). While it runs, the saver owns the
// panel: call saverTick() instead of uiTick().
//
// Styles: Skull (the boot logo, bars pulsing, drifting slowly so nothing
// burns in), Matrix (falling glyph rain), Starfield, Radar (sweep + blips).
// All use the current theme accent on black.

#pragma once
#include <stdint.h>

void saverStart(bool preview); // preview: show the chosen style even if "Off"
void saverStartStyle(uint8_t style); // debug: preview one style (SaverStyle)
void saverStop();
bool saverActive();
uint32_t saverStartedAt();    // valid while the saver is active
void saverTick();              // draws a frame when one is due (~25 fps)
void saverRenderFrame(uint32_t t); // one frame into the back buffer (captures)
