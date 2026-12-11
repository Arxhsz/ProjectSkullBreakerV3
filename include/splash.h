// Project Skull Breaker v3 — boot splash + boot screen.
//
// Splash (one timeline, SPLASH_TOTAL_MS): the skull fades in ONCE, the
// crack grows down its forehead ONCE, then three signal bars on each side
// light up inner -> outer and go dark again, SPLASH_CYCLES times. The bars
// sit at fixed radii (they never travel or overlap). The skull never moves
// and never fades out. The last cycle holds the bars while the wordmark fades in.
//
// Boot screen: the held skull + "PROJECT SKULL BREAKER" + the V3 wordmark,
// then a scrolling log of REAL init steps (main.cpp runs them). Each step
// shows a spinner while it runs, then OK / FAIL / NC (not connected).
// The skull stays centered on the 320x480 panel through both stages.

#pragma once
#include <stdint.h>

constexpr uint32_t SPLASH_INTRO_MS = 620;  // skull fade-in + crack
constexpr uint32_t SPLASH_CYCLE_MS = 1050; // one bar pulse cycle
constexpr int SPLASH_CYCLES = 3;
constexpr uint32_t SPLASH_FINAL_MS = 520;  // last light-up, bars stay on
constexpr uint32_t SPLASH_TOTAL_MS =
    SPLASH_INTRO_MS + SPLASH_CYCLES * SPLASH_CYCLE_MS + SPLASH_FINAL_MS;

void splashPlay();             // whole splash, live on the panel
void splashRender(uint32_t t); // one frame into the back buffer
// Screen-saver frame: held skull, centred (+dy), bars looping forever.
void splashSaverRender(uint32_t t, int dy, uint16_t col, bool full);

enum class BootState : uint8_t { Running, Ok, Fail, NotConnected };

void bootScreenBegin(int totalSteps, bool fromSplash); // false = draw the held skull first
void bootStep(const char *label, const char *working);  // new line with a spinner
// Finish the current line. Keeps the spinner going until the step has been
// visible for at least minMs, so fast steps are still readable.
void bootStepDone(BootState s, const char *value, uint32_t minMs = 170);
// Final line ("READY" or "n FAILED"). Returns the number of failed steps.
int bootFinish();
void bootRenderAll(); // redraw the boot screen into the back buffer (for capture)
