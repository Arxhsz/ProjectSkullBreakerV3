// Project Skull Breaker v3 — minimal fresh-start sketch.
// No modules ported from v1/v2. This just proves the toolchain/board
// config in platformio.ini boots and talks over serial. Build real
// features on top of this, one module/commit at a time.

#include <Arduino.h>
#include "pins.h"

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("Project Skull Breaker v3 — boot OK (fresh start, no modules yet)");
  Serial.println("Pin map loaded from include/pins.h — see that file for the full wiring list.");
}

void loop() {
  static uint32_t lastBeat = 0;
  if (millis() - lastBeat >= 2000) {
    lastBeat = millis();
    Serial.println("alive...");
  }
}
