// Project Skull Breaker v3 — boot splash + boot screen.
//
// Splash loop (SPLASH_LOOP_MS, under 1.5 s): skull appears -> crack grows
// down its forehead -> radio waves pulse out above the head -> skull fades.
// First and last frame are both empty, so it loops seamlessly. The skull
// never moves. Timing is driven by millis(), not frame count.
//
// After the loops, a final pass stops on the cracked skull and the boot
// screen adds the title and real init results underneath it.

#pragma once
#include <stdint.h>

constexpr uint32_t SPLASH_LOOP_MS = 1250;
constexpr uint32_t SPLASH_HOLD_MS = 1060; // final pass stops here (cracked skull)

void splashPlay(int loops);                    // loops + final pass, live on the panel
void splashRender(uint32_t t, bool finalPass); // one frame into the back buffer

void bootScreenBegin();                                   // title under the held skull
void bootLine(const char *label, const char *value, bool ok);
void bootRenderAll();                                     // redraw boot screen (for capture)
