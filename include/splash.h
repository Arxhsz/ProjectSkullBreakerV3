// Project Skull Breaker v3 — boot splash + boot screen.
//
// Splash (one timeline, SPLASH_TOTAL_MS): the skull fades in ONCE, the
// crack grows down its forehead ONCE, then three signal bars on each side
// light up inner -> outer and go dark again, SPLASH_CYCLES times. The bars
// sit at fixed radii (they never travel or overlap). The skull never moves
// and never fades out. The last cycle leaves all bars lit, and the boot
// screen adds the title and real init results underneath.
//
// The whole boot composition (bars + skull + title + init lines + progress
// bar) is centred on the 320x480 panel.

#pragma once
#include <stdint.h>

constexpr uint32_t SPLASH_INTRO_MS = 450;  // skull fade-in + crack
constexpr uint32_t SPLASH_CYCLE_MS = 800;  // one bar pulse cycle
constexpr int SPLASH_CYCLES = 3;
constexpr uint32_t SPLASH_FINAL_MS = 400;  // last light-up, bars stay on
constexpr uint32_t SPLASH_TOTAL_MS =
    SPLASH_INTRO_MS + SPLASH_CYCLES * SPLASH_CYCLE_MS + SPLASH_FINAL_MS;

void splashPlay();               // whole splash, live on the panel
void splashRender(uint32_t t);   // one frame into the back buffer

void bootScreenBegin();                                   // title under the held skull
void bootLine(const char *label, const char *value, bool ok);
void bootRenderAll();                                     // redraw boot screen (for capture)
